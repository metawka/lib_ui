#pragma once

#include "base/flat_map.h"

#include <QtCore/QByteArray>
#include <QtCore/QString>
#include <QtGui/QColor>
#include <QtGui/QImage>

namespace style {

using IconFiles = base::flat_map<QString, QByteArray>;

// Active
void ApplyIconPack(int base, IconFiles files);
[[nodiscard]] std::vector<QString> IconPackKeys();
[[nodiscard]] bool ValidIconFile(const QByteArray &file);

// Preview
[[nodiscard]] QImage IconPackSample(
	const QString &key,
	int base,
	const QByteArray &file,
	int side,
	QColor color);

namespace internal {

class IconMask;

[[nodiscard]] const IconMask *NamedPackIcon(
	const char *key,
	const IconMask *standard,
	const IconMask *solar,
	const IconMask *remix);

} // namespace internal
} // namespace style
