// This file is part of Desktop App Toolkit,
// a set of libraries for developing nice desktop applications.
//
// For license and copyright information please follow this link:
// https://github.com/desktop-app/legal/blob/master/LEGAL
//
#include "ui/style/style_core_icon.h"

#include "ui/style/style_core_palette.h"
#include "ui/style/style_core.h"
#include "ui/style/style_icon_packs.h"
#include "ui/painter.h"
#include "base/basic_types.h"

#include <QtCore/QBuffer>
#include <QtCore/QMutex>
#include <QtGui/QImageReader>
#include <QtGui/QPainter>
#include <QtSvg/QSvgRenderer>

namespace style {
namespace internal {
namespace {

[[nodiscard]] uint32 ColorKey(QColor c) {
	return (uint32(c.red()) << 24)
		| (uint32(c.green()) << 16)
		| (uint32(c.blue()) << 8)
		| uint32(c.alpha());
}

base::flat_map<const IconMask*, QImage> IconMasks;
QMutex IconMasksMutex;

base::flat_map<std::pair<const IconMask*, uint32>, QPixmap> iconPixmaps;
base::flat_set<IconData*> iconData;

// Packs
struct PackEntry {
	QString key;
	std::array<const IconMask*, 3> masks;
};
base::flat_map<const IconMask*, PackEntry> PackEntries;
base::flat_map<const IconMask*, std::unique_ptr<IconMask>> PackProxies;
base::flat_map<QString, const IconMask*> PackByKey;
IconFiles PackFiles;
QMutex PackMutex;

[[nodiscard]] QImage WhiteMask(QImage image) {
	for (auto y = 0; y != image.height(); ++y) {
		const auto line = reinterpret_cast<QRgb*>(image.scanLine(y));
		for (auto x = 0; x != image.width(); ++x) {
			const auto alpha = qAlpha(line[x]);
			line[x] = qRgba(alpha, alpha, alpha, alpha);
		}
	}
	return image;
}

[[nodiscard]] QRect InkRect(const QImage &image) {
	auto left = image.width();
	auto top = image.height();
	auto right = -1;
	auto bottom = -1;
	for (auto y = 0; y != image.height(); ++y) {
		const auto line = reinterpret_cast<const QRgb*>(
			image.constScanLine(y));
		for (auto x = 0; x != image.width(); ++x) {
			if (qBlue(line[x]) > 24) {
				left = std::min(left, x);
				right = std::max(right, x);
				top = std::min(top, y);
				bottom = y;
			}
		}
	}
	return (right < 0)
		? QRect()
		: QRect(left, top, right - left + 1, bottom - top + 1);
}

[[nodiscard]] QImage RenderIconFile(const QByteArray &file, QSize size) {
	auto result = QImage(size, QImage::Format_ARGB32_Premultiplied);
	result.fill(Qt::transparent);
	auto svg = QSvgRenderer();
	const auto trimmed = file.left(512).trimmed();
	if (trimmed.startsWith('<')) {
		if (!svg.load(file)) {
			return QImage();
		}
		auto p = QPainter(&result);
		auto hq = PainterHighQualityEnabler(p);
		const auto box = svg.viewBoxF().size().isEmpty()
			? QSizeF(svg.defaultSize())
			: svg.viewBoxF().size();
		const auto fit = box.scaled(QSizeF(size), Qt::KeepAspectRatio);
		svg.render(&p, QRectF(
			(size.width() - fit.width()) / 2.,
			(size.height() - fit.height()) / 2.,
			fit.width(),
			fit.height()));
		p.end();
		return WhiteMask(std::move(result));
	}
	auto image = QImage::fromData(file);
	if (image.isNull() || !image.hasAlphaChannel()) {
		return QImage();
	}
	image = std::move(image).convertToFormat(
		QImage::Format_ARGB32_Premultiplied
	).scaled(size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
	auto p = QPainter(&result);
	p.drawImage(
		(size.width() - image.width()) / 2,
		(size.height() - image.height()) / 2,
		image);
	p.end();
	return WhiteMask(std::move(result));
}

[[nodiscard]] QImage FitIconFile(
		const QByteArray &file,
		const QImage &base,
		bool flipX,
		bool flipY) {
	constexpr auto kProbe = 192;
	const auto target = InkRect(base);
	if (target.isEmpty()) {
		return QImage();
	}
	auto probe = RenderIconFile(file, QSize(kProbe, kProbe));
	const auto ink = InkRect(probe);
	if (ink.isEmpty()) {
		return QImage();
	}
	const auto factor = std::max(target.width(), target.height())
		/ float64(std::max(ink.width(), ink.height()));
	const auto side = std::max(int(base::SafeRound(kProbe * factor)), 1);
	if (side > 8 * std::max(base.width(), base.height())) {
		return QImage();
	}
	auto image = RenderIconFile(file, QSize(side, side));
	if (flipX || flipY) {
		image = std::move(image).mirrored(flipX, flipY);
	}
	const auto real = InkRect(image);
	auto result = QImage(base.size(), QImage::Format_ARGB32_Premultiplied);
	result.fill(Qt::transparent);
	auto p = QPainter(&result);
	const auto place = [](int from, int size, int inkFrom, int ink, int all) {
		const auto wanted = from + (size - ink) / 2;
		return std::clamp(wanted, 0, std::max(all - ink, 0)) - inkFrom;
	};
	p.drawImage(
		place(
			target.x(),
			target.width(),
			real.x(),
			real.width(),
			base.width()),
		place(
			target.y(),
			target.height(),
			real.y(),
			real.height(),
			base.height()),
		image);
	p.end();
	return result;
}

[[nodiscard]] QImage CreateIconMask(
		not_null<const IconMask*> mask,
		int scale,
		bool ignoreDpr = false) {
	auto entry = PackEntry();
	auto file = QByteArray();
	{
		QMutexLocker lock(&PackMutex);
		if (const auto i = PackEntries.find(mask); i != end(PackEntries)) {
			entry = i->second;
			if (const auto j = PackFiles.find(entry.key)
				; j != end(PackFiles)) {
				file = j->second;
			}
		}
	}
	if (!entry.key.isEmpty()) {
		const auto pack = std::clamp(IconPack(), 0, 2);
		auto base = CreateIconMask(entry.masks[pack], scale, ignoreDpr);
		if (file.isEmpty()) {
			return base;
		}
		base = std::move(base).convertToFormat(
			QImage::Format_ARGB32_Premultiplied);
		const auto dpr = base.devicePixelRatio();
		base.setDevicePixelRatio(1.);
		auto fitted = FitIconFile(
			file,
			base,
			entry.key.contains(u"_fh"_q),
			entry.key.endsWith(u"_fv"_q));
		if (fitted.isNull()) {
			fitted = std::move(base);
		}
		fitted.setDevicePixelRatio(dpr);
		return fitted;
	}
	const auto ratio = ignoreDpr ? 1 : DevicePixelRatio();
	const auto realscale = scale * ratio;

	auto data = QByteArray::fromRawData(
		reinterpret_cast<const char*>(mask->data()),
		mask->size());
	if (data.startsWith("SVG:")) {
		auto size = mask->rendered();
		data = QByteArray::fromRawData(
			data.constData() + 4,
			data.size() - 4);
		if (data.startsWith("SIZE:")) {
			data = QByteArray::fromRawData(
				data.constData() + 5,
				data.size() - 5);

			QDataStream stream(data);
			stream.setVersion(QDataStream::Qt_5_1);

			qint32 width = 0, height = 0;
			stream >> width >> height;
			Assert(stream.status() == QDataStream::Ok);

			if (size.isEmpty()) {
				size = QSize(width, height);
			}
			data = QByteArray::fromRawData(
				data.constData() + 8,
				data.size() - 8);
		}
		auto svg = QSvgRenderer(data);
		Assert(svg.isValid());
		if (size.isEmpty()) {
			size = svg.defaultSize();
		}
		const auto width = ConvertScale(size.width(), scale);
		const auto height = ConvertScale(size.height(), scale);
		auto maskImage = QImage(
			QSize(width, height) * ratio,
			QImage::Format_ARGB32_Premultiplied);
		maskImage.fill(Qt::transparent);
		maskImage.setDevicePixelRatio(ratio);
		auto p = QPainter(&maskImage);
		auto hq = PainterHighQualityEnabler(p);
		svg.render(&p, QRectF(0, 0, width, height));
		return maskImage;
	}

	auto maskImage = QImage::fromData(mask->data(), mask->size(), "PNG");
	maskImage.setDevicePixelRatio(ratio);
	Assert(!maskImage.isNull());

	// images are laid out like this:
	// 100x 200x
	// 300x
	const auto width = maskImage.width() / 3;
	const auto height = maskImage.height() / 5;
	const auto one = QRect(0, 0, width, height);
	const auto two = QRect(width, 0, width * 2, height * 2);
	const auto three = QRect(0, height * 2, width * 3, height * 3);
	if (realscale == 100) {
		return maskImage.copy(one);
	} else if (realscale == 200) {
		return maskImage.copy(two);
	} else if (realscale == 300) {
		return maskImage.copy(three);
	}
	return maskImage.copy(
		(realscale > 200) ? three : two
	).scaled(
		ConvertScale(width, scale) * ratio,
		ConvertScale(height, scale) * ratio,
		Qt::IgnoreAspectRatio,
		Qt::SmoothTransformation);
}

[[nodiscard]] QImage ResolveIconMask(not_null<const IconMask*> mask) {
	QMutexLocker lock(&IconMasksMutex);
	if (const auto i = IconMasks.find(mask); i != end(IconMasks)) {
		return i->second;
	}
	return IconMasks.emplace(
		mask,
		CreateIconMask(mask, Scale())
	).first->second;
}

[[nodiscard]] QSize readGeneratedSize(
		const IconMask *mask,
		int scale,
		bool ignoreDpr = false) {
	auto data = mask->data();
	auto size = mask->size();

	auto generateTag = qstr("GENERATE:");
	if (size > generateTag.size()
		&& !memcmp(data, generateTag.data(), generateTag.size())) {
		size -= generateTag.size();
		data += generateTag.size();
		auto sizeTag = qstr("SIZE:");
		if (size > sizeTag.size()
			&& !memcmp(data, sizeTag.data(), sizeTag.size())) {
			size -= sizeTag.size();
			data += sizeTag.size();
			auto baForStream = QByteArray::fromRawData(
				reinterpret_cast<const char*>(data),
				size);
			QDataStream stream(baForStream);
			stream.setVersion(QDataStream::Qt_5_1);

			qint32 width = 0, height = 0;
			stream >> width >> height;
			Assert(stream.status() == QDataStream::Ok);

			return QSize(
				ConvertScale(width, scale),
				ConvertScale(height, scale));
		} else {
			Unexpected("Bad data in generated icon!");
		}
	}
	return QSize();
}

} // namespace

const IconMask *PackIcon(
		const IconMask *standard,
		const IconMask *solar,
		const IconMask *remix) {
	const auto pack = IconPack();
	return (pack == 1) ? solar : (pack == 2) ? remix : standard;
}

MonoIcon::MonoIcon(const MonoIcon &other, const style::palette &palette)
: _mask(other._mask)
, _color(
	palette.colorAtIndex(
		style::main_palette::indexOfColor(other._color)))
, _padding(other._padding)
, _ownPixmap(true) {
}

MonoIcon::MonoIcon(const IconMask *mask, Color color, QMargins padding)
: _mask(mask)
, _color(std::move(color))
, _padding(padding) {
}

const IconMask *NamedPackIcon(
		const char *key,
		const IconMask *standard,
		const IconMask *solar,
		const IconMask *remix) {
	QMutexLocker lock(&PackMutex);
	if (const auto i = PackProxies.find(standard); i != end(PackProxies)) {
		return i->second.get();
	}
	auto proxy = std::make_unique<IconMask>(*standard);
	const auto result = proxy.get();
	const auto name = QString::fromLatin1(key);
	PackProxies.emplace(standard, std::move(proxy));
	PackEntries.emplace(result, PackEntry{
		.key = name,
		.masks = { standard, solar, remix },
	});
	PackByKey.emplace(name, result);
	return result;
}

void MonoIcon::reset() const {
	_maskImage = QImage();
	_colorizedImage = QImage();
	_pixmap = QPixmap();
	_size = QSize();
}

int MonoIcon::width() const {
	ensureLoaded();
	return _size.width();
}

int MonoIcon::height() const {
	ensureLoaded();
	return _size.height();
}

QSize MonoIcon::size() const {
	ensureLoaded();
	return _size;
}

QSize MonoIcon::inner() const {
	ensureLoaded();
	return _size.shrunkBy(_padding);
}

void MonoIcon::paint(QPainter &p, const QPoint &pos, int outerw) const {
	const auto partPosX = RightToLeft()
		? (outerw - pos.x() - width() + _padding.right())
		: (pos.x() + _padding.left());
	const auto partPosY = pos.y() + _padding.top();

	ensureColorized();
	if (_pixmap.isNull()) {
		p.fillRect(QRect(QPoint(partPosX, partPosY), inner()), _color);
	} else {
		p.drawPixmap(partPosX, partPosY, _pixmap);
	}
}

void MonoIcon::fill(QPainter &p, const QRect &rect) const {
	Expects(_padding.isNull());

	ensureColorized();
	if (_pixmap.isNull()) {
		p.fillRect(rect, _color);
	} else {
		p.drawPixmap(rect, _pixmap);
	}
}

void MonoIcon::paint(
		QPainter &p,
		const QPoint &pos,
		int outerw,
		QColor colorOverride) const {
	const auto partPosX = RightToLeft()
		? (outerw - pos.x() - width() + _padding.right())
		: (pos.x() + _padding.left());
	const auto partPosY = pos.y() + _padding.top();

	ensureLoaded();
	if (_pixmap.isNull()) {
		p.fillRect(
			QRect(QPoint(partPosX, partPosY), inner()),
			colorOverride);
	} else {
		ensureColorizedImage(colorOverride);
		p.drawImage(partPosX, partPosY, _colorizedImage);
	}
}

void MonoIcon::fill(
		QPainter &p,
		const QRect &rect,
		QColor colorOverride) const {
	Expects(_padding.isNull());

	ensureLoaded();
	if (_pixmap.isNull()) {
		p.fillRect(rect, colorOverride);
	} else {
		ensureColorizedImage(colorOverride);
		p.drawImage(rect, _colorizedImage);
	}
}

void MonoIcon::paint(
		QPainter &p,
		const QPoint &pos,
		int outerw,
		const style::palette &paletteOverride) const {
	auto size = readGeneratedSize(_mask, Scale());
	auto maskImage = QImage();
	if (size.isEmpty()) {
		maskImage = CreateIconMask(_mask, Scale());
		size = maskImage.size() / DevicePixelRatio();
	}

	const auto partPosX = RightToLeft()
		? (outerw - pos.x() - width() + _padding.right())
		: (pos.x() + _padding.left());
	const auto partPosY = pos.y() + _padding.top();

	if (!maskImage.isNull()) {
		auto colorized = QImage(
			maskImage.size(),
			QImage::Format_ARGB32_Premultiplied);
		colorizeImage(maskImage, _color[paletteOverride]->c, &colorized);
		p.drawImage(partPosX, partPosY, colorized);
	} else {
		p.fillRect(
			QRect(QPoint(partPosX, partPosY), inner()),
			_color[paletteOverride]);
	}
}

void MonoIcon::fill(
		QPainter &p,
		const QRect &rect,
		const style::palette &paletteOverride) const {
	Expects(_padding.isNull());

	auto size = readGeneratedSize(_mask, Scale());
	auto maskImage = QImage();
	if (size.isEmpty()) {
		maskImage = CreateIconMask(_mask, Scale());
		size = maskImage.size() / DevicePixelRatio();
	}
	if (!maskImage.isNull()) {
		auto colorized = QImage(
			maskImage.size(),
			QImage::Format_ARGB32_Premultiplied);
		colorizeImage(maskImage, _color[paletteOverride]->c, &colorized);
		p.drawImage(rect, colorized);
	} else {
		p.fillRect(rect, _color[paletteOverride]);
	}
}

QImage MonoIcon::instance(
		QColor colorOverride,
		int scale,
		bool ignoreDpr) const {
	Expects(_padding.isNull() || scale == kScaleAuto);

	if (scale == kScaleAuto) {
		ensureLoaded();
		const auto ratio = DevicePixelRatio();
		auto result = QImage(
			size() * ratio,
			QImage::Format_ARGB32_Premultiplied);
		result.setDevicePixelRatio(ratio);
		if (_pixmap.isNull()) {
			if (_padding.isNull()) {
				result.fill(colorOverride);
			} else {
				result.fill(Qt::transparent);
				auto p = QPainter(&result);
				p.fillRect(
					QRect(QPoint(), size()).marginsRemoved(_padding),
					colorOverride);
			}
		} else {
			if (!_padding.isNull()) {
				result.fill(Qt::transparent);
			}
			colorizeImage(
				_maskImage,
				colorOverride,
				&result,
				QRect(),
				QPoint(_padding.left(), _padding.top()) * ratio);
		}
		return result;
	}
	const auto ratio = ignoreDpr ? 1 : DevicePixelRatio();
	auto size = readGeneratedSize(_mask, scale, ignoreDpr);
	if (!size.isEmpty()) {
		auto result = QImage(
			size * ratio,
			QImage::Format_ARGB32_Premultiplied);
		result.setDevicePixelRatio(ratio);
		result.fill(colorOverride);
		return result;
	}
	auto mask = CreateIconMask(_mask, scale, ignoreDpr);
	auto result = QImage(mask.size(), QImage::Format_ARGB32_Premultiplied);
	result.setDevicePixelRatio(ratio);
	colorizeImage(mask, colorOverride, &result);
	return result;
}

void MonoIcon::ensureLoaded() const {
	if (_size.isValid()) {
		return;
	} else if (!_maskImage.isNull()) {
		createCachedPixmap();
		return;
	}

	_size = readGeneratedSize(_mask, Scale());
	if (!_size.isEmpty()) {
		_size = _size.grownBy(_padding);
	} else {
		_maskImage = ResolveIconMask(_mask);
		createCachedPixmap();
	}
}

void MonoIcon::ensureColorized() const {
	ensureLoaded();
	if (!_pixmap.isNull() && ColorKey(_color->c) != _pixmapColorKey) {
		createCachedPixmap();
	}
}

void MonoIcon::ensureColorizedImage(QColor color) const {
	if (_colorizedImage.isNull()) {
		_colorizedImage = QImage(
			_maskImage.size(),
			QImage::Format_ARGB32_Premultiplied);
	}
	colorizeImage(_maskImage, color, &_colorizedImage);
}

void MonoIcon::createCachedPixmap() const {
	const auto colorKey = ColorKey(_color->c);
	_pixmapColorKey = colorKey;
	if (_ownPixmap) {
		_pixmap = QPixmap::fromImage(colorizeImage(_maskImage, _color));
	} else {
		const auto key = std::make_pair(_mask, colorKey);
		auto j = iconPixmaps.find(key);
		if (j == end(iconPixmaps)) {
			auto image = colorizeImage(_maskImage, _color);
			j = iconPixmaps.emplace(
				key,
				QPixmap::fromImage(std::move(image))).first;
		}
		_pixmap = j->second;
	}
	_size = (_pixmap.size() / DevicePixelRatio()).grownBy(_padding);
}

IconData::IconData(const IconData &other, const style::palette &palette) {
	// Deliberately not created(): this copy belongs to that one palette copy,
	// which resets it itself. Registering it would put a background thread
	// building an isolated palette into the process-wide icon registry.
	// The parts keep out of the pixmap cache too, see MonoIcon::_ownPixmap.
	_parts.reserve(other._parts.size());
	for (const auto &part : other._parts) {
		_parts.push_back(MonoIcon(part, palette));
	}
}

void IconData::created() {
	_registered = true;
	iconData.emplace(this);
}

IconData::~IconData() {
	if (_registered) {
		iconData.remove(this);
	}
}

void IconData::fill(QPainter &p, const QRect &rect) const {
	if (_parts.empty()) return;

	auto partSize = _parts[0].size();
	for (const auto &part : _parts) {
		Assert(part.size() == partSize);
		part.fill(p, rect);
	}
}

void IconData::fill(QPainter &p, const QRect &rect, QColor colorOverride) const {
	if (_parts.empty()) return;

	auto partSize = _parts[0].size();
	for (const auto &part : _parts) {
		Assert(part.size() == partSize);
		part.fill(p, rect, colorOverride);
	}
}

QImage IconData::instance(
		QColor colorOverride,
		int scale,
		bool ignoreDpr) const {
	Expects(_parts.size() == 1);

	return _parts[0].instance(colorOverride, scale, ignoreDpr);
}

int IconData::width() const {
	if (_width < 0) {
		_width = 0;
		for (const auto &part : _parts) {
			accumulate_max(_width, part.width());
		}
	}
	return _width;
}

int IconData::height() const {
	if (_height < 0) {
		_height = 0;
		for (const auto &part : _parts) {
			accumulate_max(_height, part.height());
		}
	}
	return _height;
}

Icon Icon::withPalette(const style::palette &palette) const {
	Expects(_data != nullptr);

	auto result = Icon(Qt::Uninitialized);
	result._data = new IconData(*_data, palette);
	result._owner = true;
	return result;
}

void Icon::paintInCenter(QPainter &p, const QRectF &outer) const {
	const auto dx = outer.x() + (outer.width() - width()) / 2.;
	const auto dy = outer.y() + (outer.height() - height()) / 2.;
	p.translate(dx, dy);
	_data->paint(p, QPoint(), outer.x() * 2. + outer.width());
	p.translate(-dx, -dy);
}

void Icon::paintInCenter(
		QPainter &p,
		const QRectF &outer,
		QColor override) const {
	const auto dx = outer.x() + (outer.width() - width()) / 2;
	const auto dy = outer.y() + (outer.height() - height()) / 2;
	p.translate(dx, dy);
	_data->paint(p, QPoint(), outer.x() * 2 + outer.width(), override);
	p.translate(-dx, -dy);
}

void ResetIcons() {
	iconPixmaps.clear();
	for (const auto data : iconData) {
		data->reset();
	}
}

void DestroyIcons() {
	iconData.clear();
	iconPixmaps.clear();

	QMutexLocker lock(&IconMasksMutex);
	IconMasks.clear();
}

} // namespace internal

// Active
void ApplyIconPack(int base, IconFiles files) {
	{
		QMutexLocker lock(&internal::PackMutex);
		internal::PackFiles = std::move(files);
	}
	SetIconPack(base);
	{
		QMutexLocker lock(&internal::IconMasksMutex);
		internal::IconMasks.clear();
	}
	internal::ResetIcons();
}

std::vector<QString> IconPackKeys() {
	QMutexLocker lock(&internal::PackMutex);
	auto result = std::vector<QString>();
	result.reserve(internal::PackByKey.size());
	for (const auto &[key, mask] : internal::PackByKey) {
		result.push_back(key);
	}
	return result;
}

bool ValidIconFile(const QByteArray &file) {
	constexpr auto kProbe = 64;
	constexpr auto kMaxSide = 4096;
	const auto trimmed = file.left(512).trimmed();
	if (trimmed.startsWith('<')) {
		for (const auto &bad : {
				"<image",
				"<!ENTITY",
				"<!DOCTYPE",
				"<script",
				"<foreignObject",
				"file:",
				"xlink:href=\"http" }) {
			if (file.contains(bad)) {
				return false;
			}
		}
	} else {
		auto bytes = file;
		auto buffer = QBuffer(&bytes);
		const auto size = QImageReader(&buffer).size();
		if (size.isEmpty()
			|| size.width() > kMaxSide
			|| size.height() > kMaxSide) {
			return false;
		}
	}
	const auto image = internal::RenderIconFile(
		file,
		QSize(kProbe, kProbe));
	const auto ink = image.isNull()
		? QRect()
		: internal::InkRect(image);
	return !ink.isEmpty();
}

// Preview
QImage IconPackSample(
		const QString &key,
		int base,
		const QByteArray &file,
		int side,
		QColor color) {
	const auto ratio = DevicePixelRatio();
	const auto real = side * ratio;
	auto mask = QImage();
	if (!file.isEmpty()) {
		mask = internal::RenderIconFile(file, QSize(real, real));
		if (!mask.isNull()
			&& (key.contains(u"_fh"_q) || key.endsWith(u"_fv"_q))) {
			mask = std::move(mask).mirrored(
				key.contains(u"_fh"_q),
				key.endsWith(u"_fv"_q));
		}
	}
	if (mask.isNull()) {
		auto entry = internal::PackEntry();
		{
			QMutexLocker lock(&internal::PackMutex);
			const auto i = internal::PackByKey.find(key);
			if (i == end(internal::PackByKey)) {
				return QImage();
			}
			entry = internal::PackEntries[i->second];
		}
		const auto source = internal::CreateIconMask(
			entry.masks[std::clamp(base, 0, 2)],
			300,
			true
		).convertToFormat(QImage::Format_ARGB32_Premultiplied);
		mask = QImage(
			QSize(real, real),
			QImage::Format_ARGB32_Premultiplied);
		mask.fill(Qt::transparent);
		const auto ink = internal::InkRect(source);
		if (!ink.isEmpty()) {
			auto p = QPainter(&mask);
			auto hq = PainterHighQualityEnabler(p);
			const auto inner = real * 5 / 6.;
			const auto fit = QSizeF(ink.size()).scaled(
				QSizeF(inner, inner),
				Qt::KeepAspectRatio);
			p.drawImage(
				QRectF(
					(real - fit.width()) / 2.,
					(real - fit.height()) / 2.,
					fit.width(),
					fit.height()),
				source,
				QRectF(ink));
		}
	}
	mask.setDevicePixelRatio(ratio);
	auto result = QImage(mask.size(), QImage::Format_ARGB32_Premultiplied);
	result.setDevicePixelRatio(ratio);
	colorizeImage(mask, color, &result);
	return result;
}

} // namespace style
