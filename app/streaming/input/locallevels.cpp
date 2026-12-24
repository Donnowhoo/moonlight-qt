#include "locallevels.h"
#include "touchpolicy.h"
#include <QThreadPool>
#include <windows.h>
#include <mmdeviceapi.h>
#include <endpointvolume.h>
#include <wbemidl.h>
#include <wrl/client.h>
#include <cmath>
#include <string>

namespace {
using Microsoft::WRL::ComPtr;

struct Property : VARIANT {
    Property() { VariantInit(this); }
    ~Property() { VariantClear(this); }
    bool read(IWbemClassObject* object, const wchar_t* name, VARTYPE type) {
        return SUCCEEDED(object->Get(name, 0, this, nullptr, nullptr)) && vt == type;
    }
};

struct StringArg {
    BSTR value;
    explicit StringArg(const wchar_t* s) : value(SysAllocString(s)) {}
    ~StringArg() { SysFreeString(value); }
    operator BSTR() const { return value; }
};

struct Request {
    HWND owner;
    LocalLevelChange& job;
    int delta;
    bool active() const { return !job.cancelled && GetForegroundWindow() == owner && !IsIconic(owner); }

    int audio() const {
        ComPtr<IMMDeviceEnumerator> enumerator;
        ComPtr<IMMDevice> speakers;
        ComPtr<IAudioEndpointVolume> endpoint;
        float current;
        if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER,
                                    IID_PPV_ARGS(&enumerator))) ||
            FAILED(enumerator->GetDefaultAudioEndpoint(eRender, eMultimedia, &speakers)) ||
            FAILED(speakers->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_INPROC_SERVER,
                                      nullptr, reinterpret_cast<void**>(endpoint.GetAddressOf()))) ||
            FAILED(endpoint->GetMasterVolumeLevelScalar(&current))) return -1;
        const int level = DesktopTouch::adjustPercent(int(std::lround(current * 100)), delta);
        // Respect mute. Do not switch endpoints or inject a media key.
        if (!active() || FAILED(endpoint->SetMasterVolumeLevelScalar(level / 100.0f, nullptr))) return -1;
        return level;
    }

    // Resolve a single active internal display, then match the brightness and
    // method instances by the exact same WMI instance name. Fail closed.
    ComPtr<IWbemClassObject> find(IWbemServices* wmi, const wchar_t* type, std::wstring& target) const {
        ComPtr<IEnumWbemClassObject> items;
        if (FAILED(wmi->CreateInstanceEnum(StringArg(type), WBEM_FLAG_FORWARD_ONLY |
                    WBEM_FLAG_RETURN_IMMEDIATELY, nullptr, &items))) return {};
        ComPtr<IWbemClassObject> match;
        const bool discover = target.empty();
        while (active()) {
            ComPtr<IWbemClassObject> item;
            ULONG fetched = 0;
            HRESULT hr = items->Next(500, 1, &item, &fetched);
            if (hr == WBEM_S_FALSE && !fetched) return match;
            if (hr != WBEM_S_NO_ERROR || !fetched || !item) break;
            Property enabled, name, technology;
            if (!enabled.read(item.Get(), L"Active", VT_BOOL) || !enabled.boolVal ||
                !name.read(item.Get(), L"InstanceName", VT_BSTR) || !name.bstrVal || !*name.bstrVal) continue;
            if (discover) {
                if (!technology.read(item.Get(), L"VideoOutputTechnology", VT_I4) ||
                    !DesktopTouch::internalPanel(uint32_t(technology.lVal))) continue;
                target = name.bstrVal;
            }
            else if (_wcsicmp(target.c_str(), name.bstrVal)) continue;
            if (match) return {};
            match = item;
        }
        return {};
    }

    int brightness() const {
        using DesktopTouch::BrightnessCall;
        ComPtr<IWbemLocator> locator;
        ComPtr<IWbemServices> wmi;
        job.stage = "connect";
        if (FAILED(job.status = CoCreateInstance(CLSID_WbemLocator, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&locator))) ||
            FAILED(job.status = locator->ConnectServer(StringArg(L"ROOT\\WMI"), nullptr, nullptr, nullptr,
                                                       WBEM_FLAG_CONNECT_USE_MAX_WAIT, nullptr, nullptr, &wmi)) ||
            FAILED(job.status = CoSetProxyBlanket(wmi.Get(), RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, nullptr,
                                                  RPC_C_AUTHN_LEVEL_CALL, RPC_C_IMP_LEVEL_IMPERSONATE, nullptr, EOAC_NONE))) return -1;
        job.stage = "internal-panel";
        std::wstring target;
        if (!find(wmi.Get(), L"WmiMonitorConnectionParams", target)) return -1;
        job.stage = "read";
        auto panel = find(wmi.Get(), L"WmiMonitorBrightness", target);
        Property current;
        if (!panel || !current.read(panel.Get(), L"CurrentBrightness", VT_UI1) || current.bVal > 100) return -1;

        auto write = [&](int requested) {
            job.stage = "method";
            auto methods = find(wmi.Get(), L"WmiMonitorBrightnessMethods", target);
            Property path;
            if (!methods || !path.read(methods.Get(), L"__RELPATH", VT_BSTR) || !path.bstrVal)
                return BrightnessCall::Failed;
            ComPtr<IWbemClassObject> cls, parameters, signature, input, output;
            StringArg method(L"WmiSetBrightness");
            if (FAILED(job.status = wmi->GetObject(StringArg(L"WmiMonitorBrightnessMethods"), 0, nullptr, &cls, nullptr)) ||
                FAILED(job.status = cls->GetMethod(method, 0, &parameters, &signature)) || !parameters ||
                FAILED(job.status = parameters->SpawnInstance(0, &input))) return BrightnessCall::Failed;
            Property delay, level, result;
            delay.vt = VT_I4;
            delay.lVal = 0;
            level.vt = VT_UI1;
            level.bVal = BYTE(requested);
            job.stage = "parameters";
            if (FAILED(job.status = input->Put(L"Timeout", 0, &delay, 0)) ||
                FAILED(job.status = input->Put(L"Brightness", 0, &level, 0)) || !active()) return BrightnessCall::Failed;
            job.stage = "write";
            // The laptop exposes a void method. Passing an output pointer is
            // unnecessary there. Never repeat a write just to obtain a result.
            if (FAILED(job.status = wmi->ExecMethod(path.bstrVal, method, 0, nullptr, input.Get(),
                                                    signature ? output.GetAddressOf() : nullptr, nullptr)))
                return BrightnessCall::Failed;
            if (!signature) return BrightnessCall::NoOutput;
            job.stage = "return";
            if (!output) return BrightnessCall::NoOutput;
            job.status = output->Get(L"ReturnValue", 0, &result, nullptr, nullptr);
            if (job.status == HRESULT(WBEM_E_NOT_FOUND)) return BrightnessCall::NoOutput;
            if (FAILED(job.status) || (result.vt != VT_I4 && result.vt != VT_UI4)) return BrightnessCall::Failed;
            job.status = result.vt == VT_I4 ? result.lVal : long(result.ulVal);
            return job.status == 0 ? BrightnessCall::Success : BrightnessCall::Failed;
        };
        auto read = [&](int attempt) -> int {
            job.stage = "readback";
            if (!active()) return -1;
            if (attempt) Sleep(50 * attempt); // Worker only, for delayed panel updates.
            if (!active()) return -1;
            auto updated = find(wmi.Get(), L"WmiMonitorBrightness", target);
            Property value;
            return updated && value.read(updated.Get(), L"CurrentBrightness", VT_UI1) ? value.bVal : -1;
        };
        auto verified = DesktopTouch::setAndVerifyBrightness(current.bVal, delta, write, read);
        job.state = verified.state;
        switch (verified.state) {
        case DesktopTouch::BrightnessState::Verified: job.stage = "verified"; break;
        case DesktopTouch::BrightnessState::Unchanged: job.stage = "unchanged"; break;
        case DesktopTouch::BrightnessState::Adjusted: job.stage = "adjusted"; break;
        default: break;
        }
        return verified.value;
    }
};
}

std::shared_ptr<LocalLevelChange> LocalLevelChange::start(void* owner, bool volume, int delta)
{
    auto change = std::make_shared<LocalLevelChange>();
    change->volume = volume;
    QThreadPool::globalInstance()->start([change, owner, delta]() {
        int value = -1;
        Request request{static_cast<HWND>(owner), *change, delta};
        if (request.active() && SUCCEEDED(change->status = CoInitializeEx(nullptr, COINIT_MULTITHREADED))) {
            if (change->volume) change->stage = "volume";
            value = change->volume ? request.audio() : request.brightness();
            CoUninitialize();
        }
        change->result = value;
    });
    return change;
}
