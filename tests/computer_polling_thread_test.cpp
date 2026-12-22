#include "../app/backend/computerpollingthread.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QSemaphore>
#include <cstdlib>
#include <iostream>

// Exercise the actual wait/stop protocol without starting discovery or contacting hosts.
class TestWorker final : public ComputerPollingThread
{
public:
    QSemaphore entered;
    bool timedOut = false;
    bool stopped = false;

    void run() override
    {
        entered.release();
        timedOut = waitForNextPoll();
        stopped = stopRequested();
    }
};

static void check(bool ok, const char* message)
{
    if (!ok) {
        std::cerr << message << std::endl;
        std::abort();
    }
}

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    TestWorker beforeStart;
    beforeStart.requestStop();
    beforeStart.start();
    check(beforeStart.wait(1000) && beforeStart.stopped && !beforeStart.timedOut,
          "lost stop before waiting");

    qint64 slowest = 0;
    for (int i = 0; i < 100; i++) {
        TestWorker worker;
        worker.start();
        check(worker.entered.tryAcquire(1, 2000), "worker did not start");
        if (i % 2) QThread::msleep(2);
        QElapsedTimer time;
        time.start();
        worker.requestStop();
        worker.requestStop();
        check(worker.wait(1000) && worker.stopped && !worker.timedOut, "lost or late stop");
        slowest = qMax(slowest, time.elapsed());
    }

    TestWorker normal;
    QElapsedTimer time;
    time.start();
    normal.start();
    check(normal.wait(6000) && normal.timedOut && !normal.stopped, "normal poll interrupted");
    check(time.elapsed() >= 2950, "poll interval shortened");
    std::cout << "PASS: early stop, 100 stop races, longest join " << slowest
              << " ms, next poll " << time.elapsed() << " ms" << std::endl;
}
