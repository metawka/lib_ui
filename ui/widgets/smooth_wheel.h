// This file is part of Desktop App Toolkit,
// a set of libraries for developing nice desktop applications.
//
// For license and copyright information please follow this link:
// https://github.com/desktop-app/legal/blob/master/LEGAL
//
#pragma once

#include <QtGui/QWheelEvent>
#include <algorithm>
#include <limits>

namespace Ui {

[[nodiscard]] inline int SmoothWheelTotal(int remaining, int step) {
	if ((remaining < 0 && step > 0) || (remaining > 0 && step < 0)) {
		remaining = 0;
	}
	const auto sum = static_cast<long long>(remaining) + step;
	return int(std::clamp(sum,
		static_cast<long long>(std::numeric_limits<int>::min()),
		static_cast<long long>(std::numeric_limits<int>::max())));
}

// Qt 6.12 on Wayland includes pixelDelta even for a discrete mouse wheel.
// Keep continuous/synthesized gestures on their existing scrolling path.
[[nodiscard]] inline bool IsSmoothWheelInput(
		const QWheelEvent *event,
		bool wayland) {
	if (event->pixelDelta().isNull()) {
		return true;
	}
	// On Wayland Qt can associate mouse and touchpad events with the same
	// seat device, so the device type does not identify this wheel event.
	return wayland
		&& event->source() == Qt::MouseEventNotSynthesized;
}

} // namespace Ui
