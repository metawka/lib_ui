#include "ui/widgets/smooth_wheel.h"
#include <QtGui/QGuiApplication>
#include <QtGui/QPointingDevice>
#include <cstdio>

int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    using Device = QInputDevice::DeviceType;
    using Point = QPointingDevice::PointerType;
    QPointingDevice mouse("mouse", 1, Device::Mouse, Point::Generic,
        QInputDevice::Capability::Position, 1, 3);
    QPointingDevice touchpad("touchpad", 2, Device::TouchPad, Point::Finger,
        QInputDevice::Capability::Position | QInputDevice::Capability::PixelScroll, 2, 0);
    int failures = 0;
    auto check = [&](const char *name, const QPoint &pixel, const QPoint &angle,
                     Qt::ScrollPhase phase, Qt::MouseEventSource source,
                     const QPointingDevice *device, bool wayland, bool expected) {
        QWheelEvent event(QPointF(1,1), QPointF(1,1), pixel, angle,
                          Qt::NoButton, Qt::NoModifier, phase, false, source, device);
        const bool got = Ui::IsSmoothWheelInput(&event, wayland);
        std::printf("%s: %s\n", got == expected ? "PASS" : "FAIL", name);
        failures += got != expected;
    };
    check("Wayland physical wheel down", {0,-15}, {0,-120}, Qt::NoScrollPhase,
          Qt::MouseEventNotSynthesized, &mouse, true, true);
    check("Wayland physical wheel up", {0,15}, {0,120}, Qt::NoScrollPhase,
          Qt::MouseEventNotSynthesized, &mouse, true, true);
    check("Wayland high resolution wheel", {0,4}, {0,30}, Qt::NoScrollPhase,
          Qt::MouseEventNotSynthesized, &mouse, true, true);
    check("synthesized continuous scroll", {0,15}, {0,120}, Qt::NoScrollPhase,
          Qt::MouseEventSynthesizedBySystem, &mouse, true, false);
    check("application synthesized scroll", {0,15}, {0,120}, Qt::NoScrollPhase,
          Qt::MouseEventSynthesizedByApplication, &mouse, true, false);
    check("Wayland seat labeled touchpad carries physical wheel", {0,15}, {0,120}, Qt::NoScrollPhase,
          Qt::MouseEventNotSynthesized, &touchpad, true, true);
    check("Wayland touchpad without phase", {0,15}, {0,120}, Qt::NoScrollPhase,
          Qt::MouseEventSynthesizedBySystem, &touchpad, true, false);
    check("touchpad gesture", {0,15}, {0,120}, Qt::ScrollUpdate,
          Qt::MouseEventSynthesizedBySystem, &touchpad, true, false);
    check("X11 pixel gesture unchanged", {0,15}, {0,120}, Qt::NoScrollPhase,
          Qt::MouseEventNotSynthesized, &mouse, false, false);
    check("classic wheel unchanged", {0,0}, {0,120}, Qt::NoScrollPhase,
          Qt::MouseEventNotSynthesized, &mouse, false, true);
    auto total = [&](const char *name, int remaining, int step, int expected) {
        const auto got = Ui::SmoothWheelTotal(remaining, step);
        std::printf("%s: %s\n", got == expected ? "PASS" : "FAIL", name);
        failures += got != expected;
    };
    total("same direction accumulates", 200, 40, 240);
    total("reverse immediately positive to negative", 200, -40, -40);
    total("reverse immediately negative to positive", -200, 40, 40);
    total("overflow saturates", 2147483640, 40, 2147483647);
    return failures ? 1 : 0;
}
