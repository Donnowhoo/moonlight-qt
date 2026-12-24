#pragma once

#include "touchpolicy.h"
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <cmath>

namespace DesktopTouch {
// Paint into the popup's premultiplied DIB, or an offscreen image for tests.
// All dimensions below are logical pixels. No widget or event loop is needed.
constexpr int levelWidth = 300, levelHeight = 96;

inline void drawLevelIcon(QPainter& p, LevelKind kind, QColor accent, int value)
{
    p.save();
    p.translate(29, 26);
    p.setPen(QPen(accent, 1.85, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    if (kind == LevelKind::Brightness) {
        p.drawEllipse(QPointF(), 5.0, 5.0);
        for (int i = 0; i < 8; ++i) {
            p.drawLine(QPointF(0, -8), QPointF(0, -10));
            p.rotate(45);
        }
    }
    else if (kind == LevelKind::Volume) {
        QPainterPath speaker;
        speaker.moveTo(-10, -3); speaker.lineTo(-6, -3); speaker.lineTo(-1, -8);
        speaker.lineTo(-1, 8); speaker.lineTo(-6, 3); speaker.lineTo(-10, 3); speaker.closeSubpath();
        p.drawPath(speaker);
        if (value == 0) {
            p.drawLine(4, -3, 10, 3); p.drawLine(4, 3, 10, -3);
        }
        else {
            p.drawArc(QRectF(-6, -6, 12, 12), -40 * 16, 80 * 16);
            p.drawArc(QRectF(-10, -10, 20, 20), -43 * 16, 86 * 16);
        }
    }
    else {
        p.drawEllipse(QPointF(), 9, 9);
        p.setBrush(accent);
        p.drawPie(QRectF(-9, -9, 18, 18), 90 * 16, 180 * 16);
    }
    p.restore();
}

inline void paintLevel(QImage& image, LevelKind kind, int value, BrightnessState state)
{
    image.fill(Qt::transparent);
    QPainter p(&image);
    p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);
    p.scale(double(image.width()) / levelWidth, double(image.height()) / levelHeight);
    const QColor ink(20, 28, 41, 244), primary(248, 250, 255), secondary(185, 198, 218);
    const QColor accent = kind == LevelKind::Brightness ? QColor(255, 206, 102) :
                          kind == LevelKind::Volume ? QColor(115, 217, 245) : QColor(192, 171, 255);
    p.setBrush(ink);
    p.setPen(QPen(QColor(255, 255, 255, 55), 1));
    p.drawRoundedRect(QRectF(0.5, 0.5, levelWidth - 1, levelHeight - 1), 17, 17);
    auto text = [&](int x, int y, int width, int size, QColor color, const QString& s,
                    int align = Qt::AlignLeft, bool bold = false) {
        QFont font(QStringLiteral("Malgun Gothic"));
        font.setPixelSize(size);
        font.setBold(bold);
        p.setFont(font);
        p.setPen(color);
        p.drawText(QRectF(x, y - 15, width, 30), align | Qt::AlignVCenter | Qt::TextSingleLine, s);
    };
    const auto range = levelScale(kind);
    const bool atLow = value == range.low, atHigh = value == range.high;
    drawLevelIcon(p, kind, accent, value);
    text(49, 26, 108, 15, primary, kind == LevelKind::Brightness ? QStringLiteral("화면 밝기") :
         kind == LevelKind::Volume ? QStringLiteral("기기 음량") : QStringLiteral("영상 감마"), Qt::AlignLeft, true);
    if (value < 0) {
        text(18, 61, 266, 13, secondary, state == BrightnessState::Unconfirmed ? QStringLiteral("적용한 밝기를 확인할 수 없습니다") :
             kind == LevelKind::Gamma ? QStringLiteral("D3D11 SDR 영상에서 조절할 수 있습니다") :
             kind == LevelKind::Volume ? QStringLiteral("재생 장치를 확인하세요") : QStringLiteral("내장 화면 밝기를 조절할 수 없습니다"));
        return;
    }
    if (atLow || atHigh)
        text(151, 26, 56, 13, accent, atLow ? QStringLiteral("최소") : QStringLiteral("최대"), Qt::AlignRight, true);
    else if (kind == LevelKind::Brightness && state == BrightnessState::Unchanged)
        text(146, 26, 61, 12, secondary, QStringLiteral("변동 없음"), Qt::AlignRight);
    text(209, 25, 73, 22, primary, QString::number(value) + QLatin1Char('%'), Qt::AlignRight, true);
    constexpr double left = 22, length = levelWidth - 2 * left;
    const double pos = left + range.fraction(value) * length;
    p.setPen(QPen(QColor(76, 89, 109), 6, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(QPointF(left, 53), QPointF(left + length, 53));
    p.setPen(QPen(accent, 6, Qt::SolidLine, Qt::RoundCap));
    if (!atLow) p.drawLine(QPointF(left, 53), QPointF(pos, 53));
    if (kind == LevelKind::Gamma) {
        const double neutral = left + range.fraction(100) * length;
        p.setPen(QPen(secondary, 1.5));
        p.drawLine(QPointF(neutral, 47), QPointF(neutral, 59));
        text(int(neutral) - 42, 75, 84, 11, secondary, QStringLiteral("기본 100%"), Qt::AlignCenter);
    }
    p.setPen(QPen(ink, 2));
    p.setBrush(accent);
    p.drawEllipse(QPointF(pos, 53), 6, 6);
    text(18, 75, 76, 12, atLow ? accent : secondary, QStringLiteral("최소 %1%").arg(range.low));
    text(205, 75, 77, 12, atHigh ? accent : secondary, QStringLiteral("최대 %1%").arg(range.high), Qt::AlignRight);
}
}
