// This file is part of Desktop App Toolkit,
// a set of libraries for developing nice desktop applications.
//
// For license and copyright information please follow this link:
// https://github.com/desktop-app/legal/blob/master/LEGAL
//
#include "ui/widgets/buttons.h"

#include "ui/effects/ripple_animation.h"
#include "ui/effects/cross_animation.h"
#include "ui/effects/numbers_animation.h"
#include "ui/image/image_prepare.h"
#include "ui/text/text_utilities.h"
#include "ui/widgets/checkbox.h"
#include "ui/painter.h"
#include "ui/rect.h"
#include "ui/qt_object_factory.h"
#include "ui/round_rect.h"
#include "ui/wrap/vertical_layout.h"
#include "styles/palette.h"

#include <QtGui/QtEvents>
#include <QtGui/QPainterPath>

namespace Ui {
namespace {

class SimpleRippleButton : public RippleButton {
public:
	using RippleButton::RippleButton;

protected:
	QPoint prepareRippleStartPosition() const override final {
		const auto result = mapFromGlobal(QCursor::pos());
		return rect().contains(result)
			? result
			: DisabledRippleStartPosition();
	}

};

class SimpleCircleButton final : public SimpleRippleButton {
public:
	using SimpleRippleButton::SimpleRippleButton;

protected:
	QImage prepareRippleMask() const override final {
		return RippleAnimation::EllipseMask(size());
	}

};

class SimpleRoundButton final : public SimpleRippleButton {
public:
	using SimpleRippleButton::SimpleRippleButton;

protected:
	QImage prepareRippleMask() const override final {
		return RippleAnimation::RoundRectMask(size(), st::buttonRadius);
	}

};

[[nodiscard]] bool IsGroupedItem(QWidget *w) {
	if (const auto button = dynamic_cast<SettingsButton*>(w)) {
		return (button->st().textBg->c.alpha() == 255);
	}
	return w->property("md3GroupedRow").toBool();
}

[[nodiscard]] bool ContainsGroupedEdge(QWidget *w, bool top, int depth) {
	if (IsGroupedItem(w)) {
		return true;
	} else if (depth <= 0) {
		return false;
	}
	for (const auto child : w->children()) {
		const auto widget = qobject_cast<QWidget*>(child);
		if (!widget || !widget->isVisibleTo(w) || widget->height() <= 0) {
			continue;
		}
		const auto geometry = widget->geometry();
		const auto touches = top
			? (geometry.top() <= 0)
			: (geometry.bottom() >= w->height() - 1);
		if (touches
			&& geometry.width() * 2 >= w->width()
			&& ContainsGroupedEdge(widget, top, depth - 1)) {
			return true;
		}
	}
	return false;
}

[[nodiscard]] int GroupedEdgePoke(QWidget *w, bool top, int depth) {
	if (IsGroupedItem(w)) {
		return 0;
	} else if (depth <= 0) {
		return -1;
	}
	auto result = -1;
	for (const auto child : w->children()) {
		const auto widget = qobject_cast<QWidget*>(child);
		if (!widget || !widget->isVisibleTo(w) || widget->height() <= 0) {
			continue;
		}
		const auto geometry = widget->geometry();
		const auto touches = top
			? (geometry.top() <= 0)
			: (geometry.bottom() >= w->height() - 1);
		if (!touches || geometry.width() * 2 < w->width()) {
			continue;
		}
		const auto inner = GroupedEdgePoke(widget, top, depth - 1);
		if (inner >= 0) {
			const auto own = top
				? -geometry.top()
				: (geometry.bottom() + 1 - w->height());
			result = std::max(result, inner + std::max(own, 0));
		}
	}
	return result;
}

[[nodiscard]] int GroupedNeighbourOverlap(QWidget *self, bool above) {
	auto current = self;
	auto poke = 0;
	for (auto level = 0; level != 6; ++level) {
		const auto parent = current->parentWidget();
		if (!parent || current->isWindow()) {
			return -1;
		}
		const auto geometry = current->geometry();
		const auto limit = geometry.height() / 3;
		auto found = (QWidget*)nullptr;
		auto overlap = 0;
		for (const auto child : parent->children()) {
			const auto widget = qobject_cast<QWidget*>(child);
			if (!widget
				|| widget == current
				|| !widget->isVisibleTo(parent)
				|| widget->height() <= 0) {
				continue;
			}
			const auto other = widget->geometry();
			if (other.right() < geometry.left()
				|| other.left() > geometry.right()) {
				continue;
			}
			const auto shift = above
				? (other.bottom() + 1 - geometry.top())
				: (geometry.bottom() + 1 - other.top());
			const auto outside = above
				? (other.top() < geometry.top())
				: (other.bottom() > geometry.bottom());
			if (outside
				&& shift >= 0
				&& shift <= std::min(limit, other.height() / 3)) {
				found = widget;
				overlap = shift;
				break;
			}
		}
		if (found) {
			const auto edge = GroupedEdgePoke(found, !above, 8);
			return (edge >= 0) ? (overlap + edge + poke) : -1;
		}
		const auto atEdge = above
			? (geometry.top() <= 0)
			: (geometry.bottom() >= parent->height() - 1);
		if (!atEdge) {
			return -1;
		}
		poke += std::max(above
			? -geometry.top()
			: (geometry.bottom() + 1 - parent->height()), 0);
		current = parent;
	}
	return -1;
}

[[nodiscard]] bool GroupedNeighbour(QWidget *self, bool above) {
	return GroupedNeighbourOverlap(self, above) >= 0;
}

[[nodiscard]] QPainterPath GroupedPath(
		QRectF r,
		float64 top,
		float64 bottom) {
	auto path = QPainterPath();
	path.moveTo(r.left() + top, r.top());
	path.lineTo(r.right() - top, r.top());
	path.arcTo(r.right() - 2 * top, r.top(), 2 * top, 2 * top, 90, -90);
	path.lineTo(r.right(), r.bottom() - bottom);
	path.arcTo(
		r.right() - 2 * bottom,
		r.bottom() - 2 * bottom,
		2 * bottom,
		2 * bottom,
		0,
		-90);
	path.lineTo(r.left() + bottom, r.bottom());
	path.arcTo(
		r.left(),
		r.bottom() - 2 * bottom,
		2 * bottom,
		2 * bottom,
		270,
		-90);
	path.lineTo(r.left(), r.top() + top);
	path.arcTo(r.left(), r.top(), 2 * top, 2 * top, 180, -90);
	path.closeSubpath();
	return path;
}

[[nodiscard]] QColor GroupedMix(QColor a, QColor b, float64 amount) {
	return QColor(
		int(a.red() + (b.red() - a.red()) * amount),
		int(a.green() + (b.green() - a.green()) * amount),
		int(a.blue() + (b.blue() - a.blue()) * amount));
}

} // namespace

LinkButton::LinkButton(
	QWidget *parent,
	const QString &text,
	const style::LinkButton &st)
: AbstractButton(parent)
, _st(st)
, _text(text)
, _textWidth(st.font->width(_text)) {
	resizeToText();
	setCursor(style::cur_pointer);
}

void LinkButton::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);

	const auto &font = (isOver() ? _st.overFont : _st.font);
	const auto pen = _textFgOverride.has_value()
		? QPen(*_textFgOverride)
		: isOver()
		? _st.overColor
		: _st.color;
	p.setFont(font);
	p.setPen(pen);
	const auto left = _st.padding.left();
	const auto top = _st.padding.top() + font->ascent;
	if (width() < naturalWidth()) {
		const auto available = width() - left - _st.padding.right();
		p.drawText(left, top, font->elided(_text, available));
	} else {
		p.drawText(left, top, _text);
	}
}

void LinkButton::setText(const QString &text) {
	_text = text;
	_textWidth = _st.font->width(_text);
	accessibilityNameChanged();
	resizeToText();
	update();
}

void LinkButton::resizeToText() {
	setNaturalWidth(_st.padding.left() + _textWidth + _st.padding.right());
}

int LinkButton::resizeGetHeight(int newWidth) {
	return _st.padding.top() + _st.font->height + _st.padding.bottom();
}

void LinkButton::setColorOverride(std::optional<QColor> textFg) {
	_textFgOverride = textFg;
	update();
}

void LinkButton::onStateChanged(State was, StateChangeSource source) {
	update();
}

RippleButton::RippleButton(QWidget *parent, const style::RippleAnimation &st)
: AbstractButton(parent)
, _st(st) {
}

void RippleButton::clearState() {
	AbstractButton::clearState();
	finishAnimating();
}

void RippleButton::finishAnimating() {
	if (_ripple) {
		_ripple.reset();
		update();
	}
}

void RippleButton::setForceRippled(
		bool rippled,
		anim::type animated) {
	if (_forceRippled != rippled) {
		_forceRippled = rippled;
		if (_forceRippled) {
			_forceRippledSubscription = style::PaletteChanged(
			) | rpl::filter([=] {
				return _ripple != nullptr;
			}) | rpl::on_next([=] {
				_ripple->forceRepaint();
			});
			ensureRipple();
			if (_ripple->empty()) {
				_ripple->addFading();
			} else {
				_ripple->lastUnstop();
			}
		} else {
			if (_ripple) {
				_ripple->lastStop();
			}
			_forceRippledSubscription.destroy();
		}
	}
	if (animated == anim::type::instant && _ripple) {
		_ripple->lastFinish();
	}
	update();
}

void RippleButton::paintRipple(
		QPainter &p,
		const QPoint &point,
		const QColor *colorOverride) {
	paintRipple(p, point.x(), point.y(), colorOverride);
}

void RippleButton::paintRipple(QPainter &p, int x, int y, const QColor *colorOverride) {
	if (_ripple) {
		_ripple->paint(p, x, y, width(), colorOverride);
		if (_ripple->empty()) {
			_ripple.reset();
		}
	}
}

void RippleButton::onStateChanged(State was, StateChangeSource source) {
	update();

	auto wasDown = static_cast<bool>(was & StateFlag::Down);
	auto down = isDown();
	if (!_st.showDuration || down == wasDown || _forceRippled) {
		return;
	}

	if (down && (source == StateChangeSource::ByPress)) {
		// Start a ripple only from mouse press.
		auto position = prepareRippleStartPosition();
		if (position != DisabledRippleStartPosition()) {
			ensureRipple();
			_ripple->add(position);
		}
	} else if (!down && _ripple) {
		// Finish ripple anyway.
		_ripple->lastStop();
	}
}

void RippleButton::ensureRipple() {
	if (!_ripple) {
		_ripple = std::make_unique<RippleAnimation>(_st, prepareRippleMask(), [this] { update(); });
	}
}

QImage RippleButton::prepareRippleMask() const {
	return RippleAnimation::RectMask(size());
}

QPoint RippleButton::prepareRippleStartPosition() const {
	return mapFromGlobal(QCursor::pos());
}

RippleButton::~RippleButton() = default;

FlatButton::FlatButton(
	QWidget *parent,
	const QString &text,
	const style::FlatButton &st)
: RippleButton(parent, st.ripple)
, _text(text)
, _st(st) {
	if (_st.width < 0) {
		_width = textWidth() - _st.width;
	} else if (!_st.width) {
		_width = textWidth() + _st.height - _st.font->height;
	} else {
		_width = _st.width;
	}
	resize(_width, Md3PillHeight(_st));
	if (_st.exdRadius > 0 && style::Md3Enabled()) {
		SetMd3Panel(this, { _st.exdMargins, _st.exdRadius });
	}
}

void FlatButton::setText(const QString &text) {
	_text = text;
	accessibilityNameChanged();
	update();
}

void FlatButton::setWidth(int w) {
	_width = w;
	if (_width < 0) {
		_width = textWidth() - _st.width;
	} else if (!_width) {
		_width = textWidth() + _st.height - _st.font->height;
	}
	resize(_width, height());
}

void FlatButton::setColorOverride(std::optional<QColor> color) {
	_colorOverride = color;
	update();
}

int32 FlatButton::textWidth() const {
	return _st.font->width(_text);
}

void FlatButton::onStateChanged(State was, StateChangeSource source) {
	RippleButton::onStateChanged(was, source);
	update();
}

bool FlatButton::exdPill() const {
	return (_st.exdRadius > 0) && style::Md3Floating();
}

QRect FlatButton::exdPillRect() const {
	return rect().marginsRemoved(_st.exdMargins);
}

QImage FlatButton::prepareRippleMask() const {
	if (!exdPill()) {
		return RippleButton::prepareRippleMask();
	}
	const auto pill = exdPillRect();
	return RippleAnimation::RoundRectMask(
		pill.size(),
		std::min(_st.exdRadius, pill.height() / 2));
}

QPoint FlatButton::prepareRippleStartPosition() const {
	const auto result = RippleButton::prepareRippleStartPosition();
	return exdPill() ? (result - exdPillRect().topLeft()) : result;
}

void FlatButton::paintEvent(QPaintEvent *e) {
	QPainter p(this);

	if (exdPill()) {
		const auto pill = exdPillRect();
		const auto radius = std::min(_st.exdRadius, pill.height() / 2);
		PaintMd3Pill(p, this, pill, radius, _st.bgColor->c, isOver());
		paintRipple(p, pill.topLeft());

		p.setFont(isOver() ? _st.overFont : _st.font);
		p.setRenderHint(QPainter::TextAntialiasing);
		if (_colorOverride) {
			p.setPen(*_colorOverride);
		} else {
			p.setPen(isOver() ? _st.overColor : _st.color);
		}
		auto text = _text;
		if (!text.isEmpty() && text == text.toUpper()) {
			text = text.left(1) + text.mid(1).toLower();
		}
		p.drawText(
			pill.marginsRemoved(_textMargins),
			text,
			style::al_center);
		return;
	}

	const auto inner = QRect(0, height() - _st.height, width(), _st.height);
	p.fillRect(inner, isOver() ? _st.overBgColor : _st.bgColor);

	paintRipple(p, 0, 0);

	p.setFont(isOver() ? _st.overFont : _st.font);
	p.setRenderHint(QPainter::TextAntialiasing);
	if (_colorOverride) {
		p.setPen(*_colorOverride);
	} else {
		p.setPen(isOver() ? _st.overColor : _st.color);
	}

	const auto textRect = inner.marginsRemoved(
		_textMargins
	).marginsRemoved(
		{ 0, _st.textTop, 0, 0 }
	);
	p.drawText(textRect, _text, style::al_top);
}

void FlatButton::setTextMargins(QMargins margins) {
	_textMargins = margins;
	update();
}

RoundButton::RoundButton(
	QWidget *parent,
	rpl::producer<QString> text,
	const style::RoundButton &st)
: RippleButton(parent, st.ripple)
, _textFull(std::move(text) | rpl::map(Text::WithEntities))
, _st(st)
, _roundRect(st.radius ? st.radius : st::buttonRadius, _st.textBg)
, _roundRectOver(st.radius ? st.radius : st::buttonRadius, _st.textBgOver)
, _fullRadius(st.fullRadius) {
	_textFull.value(
	) | rpl::on_next([=](const TextWithEntities &text) {
		accessibilityNameChanged();
		resizeToText(text);
	}, lifetime());
}

void RoundButton::setTextTransform(RoundButtonTextTransform transform) {
	_transform = transform;
	resizeToText(_textFull.current());
}

void RoundButton::setText(rpl::producer<QString> text) {
	_textFull = std::move(text) | rpl::map(Text::WithEntities);
}

void RoundButton::setText(rpl::producer<TextWithEntities> text) {
	_textFull = std::move(text);
}

void RoundButton::setContext(const Text::MarkedContext &context) {
	_context = context;
	resizeToText(_textFull.current());
}

void RoundButton::setNumbersText(const QString &numbersText, int numbers) {
	if (numbersText.isEmpty()) {
		_numbers.reset();
	} else {
		if (!_numbers) {
			const auto &font = _st.style.font;
			_numbers = std::make_unique<NumbersAnimation>(font, [this] {
				numbersAnimationCallback();
			});
		}
		_numbers->setText(numbersText, numbers);
	}
	resizeToText(_textFull.current());
}

void RoundButton::setWidthChangedCallback(Fn<void()> callback) {
	if (!_numbers) {
		const auto &font = _st.style.font;
		_numbers = std::make_unique<NumbersAnimation>(font, [this] {
			numbersAnimationCallback();
		});
	}
	_numbers->setWidthChangedCallback(std::move(callback));
}

void RoundButton::setBrushOverride(std::optional<QBrush> brush) {
	_brushOverride = std::move(brush);
	update();
}

void RoundButton::setRippleOverride(std::optional<QColor> color) {
	_rippleOverride = std::move(color);
	update();
}

void RoundButton::setPenOverride(std::optional<QPen> pen) {
	_penOverride = std::move(pen);
	update();
}

void RoundButton::setTextFgOverride(std::optional<QColor> textFg) {
	_textFgOverride = std::move(textFg);
	update();
}

void RoundButton::setIconOverride(const style::icon *icon) {
	_iconOverride = icon;
	update();
}

void RoundButton::finishNumbersAnimation() {
	if (_numbers) {
		_numbers->finishAnimating();
	}
}

void RoundButton::numbersAnimationCallback() {
	resizeToText(_textFull.current());
}

void RoundButton::setFullWidth(int newFullWidth) {
	_fullWidthOverride = newFullWidth;
	resizeToText(_textFull.current());
}

void RoundButton::setFullRadius(bool enabled) {
	_fullRadius = enabled;
	update();
}

void RoundButton::setCornerRadii(
		int topLeft,
		int topRight,
		int bottomLeft,
		int bottomRight) {
	_cornerRadii = { { topLeft, topRight, bottomLeft, bottomRight } };
	update();
}

void RoundButton::resizeToText(const TextWithEntities &text) {
	if (_transform == RoundButtonTextTransform::ToUpper) {
		_text.setMarkedText(
			_st.style,
			{ Text::Upper(text.text), text.entities },
			kMarkupTextOptions,
			_context);
	} else {
		_text.setMarkedText(_st.style, text, kMarkupTextOptions, _context);
	}
	int innerWidth = _text.maxWidth() + addedWidth();
	if (_fullWidthOverride > 0) {
		const auto padding = _fullRadius
			? (_st.padding.left() + _st.padding.right())
			: 0;
		resize(
			_fullWidthOverride + padding,
			_st.height + _st.padding.top() + _st.padding.bottom());
	} else if (_fullWidthOverride < 0) {
		resize(
			innerWidth - _fullWidthOverride,
			_st.height + _st.padding.top() + _st.padding.bottom());
	} else if (_st.width <= 0) {
		resize(
			innerWidth - _st.width + _st.padding.left() + _st.padding.right(),
			_st.height + _st.padding.top() + _st.padding.bottom());
	} else {
		resize(
			_st.width + _st.padding.left() + _st.padding.right(),
			_st.height + _st.padding.top() + _st.padding.bottom());
	}
	setNaturalWidth(width());

	update();
}

int RoundButton::addedWidth() const {
	auto result = 0;
	if (_numbers) {
		result += (result ? _st.numbersSkip : 0) + _numbers->countWidth();
	}
	if (!_st.icon.empty() && _st.iconPosition.x() < 0) {
		result += _st.icon.width() - _st.iconPosition.x();
	}
	return result;
}

int RoundButton::contentWidth() const {
	auto result = _text.maxWidth() + addedWidth();
	if (_fullWidthOverride < 0) {
		return result;
	} else if (_fullWidthOverride > 0) {
		const auto padding = _fullRadius
			? (_st.padding.left() + _st.padding.right())
			: 0;
		const auto delta = _st.height - _st.style.font->height;
		if (_fullWidthOverride < result + delta) {
			return std::max(_fullWidthOverride - delta - padding, 1);
		}
	}
	return std::min(
		result,
		width() - _st.padding.left() - _st.padding.right());
}

void RoundButton::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);

	auto innerWidth = contentWidth();
	auto rounded = rect().marginsRemoved(_st.padding);
	if (_fullWidthOverride < 0) {
		rounded = QRect(0, rounded.top(), innerWidth - _fullWidthOverride, rounded.height());
	}
	const auto drawRect = [&](const RoundRect &rect) {
		const auto fill = myrtlrect(rounded);
		if (_fullRadius) {
			const auto radius = rounded.height() / 2;
			PainterHighQualityEnabler hq(p);
			p.setPen(_penOverride ? *_penOverride : Qt::NoPen);
			p.setBrush(_brushOverride ? *_brushOverride : rect.color()->b);
			p.drawRoundedRect(fill, radius, radius);
		} else if (_cornerRadii) {
			auto hq = PainterHighQualityEnabler(p);
			p.setPen(_penOverride ? *_penOverride : Qt::NoPen);
			p.setBrush(_brushOverride ? *_brushOverride : rect.color()->b);
			p.drawPath(
				ComplexRoundedRectPath(
					fill,
					(*_cornerRadii)[0],
					(*_cornerRadii)[1],
					(*_cornerRadii)[2],
					(*_cornerRadii)[3]));
		} else if (_brushOverride) {
			PainterHighQualityEnabler hq(p);
			p.setPen(_penOverride ? *_penOverride : Qt::NoPen);
			p.setBrush(*_brushOverride);
			const auto radius = _st.radius ? _st.radius : st::buttonRadius;
			p.drawRoundedRect(fill, radius, radius);
		} else {
			rect.paint(p, fill);
		}
	};
	if (_penOverride && !_rippleOverride) {
		paintRipple(p, rounded.topLeft());
	}
	drawRect(_roundRect);

	auto over = isOver();
	auto down = isDown();
	if (!_brushOverride && (over || down)) {
		drawRect(_roundRectOver);
	}

	if (!_penOverride || _rippleOverride) {
		paintRipple(
			p,
			rounded.topLeft(),
			_rippleOverride ? &*_rippleOverride : nullptr);
	}

	const auto textTop = _st.padding.top() + _st.textTop;
	auto textLeft = _st.padding.left()
		+ ((width()
			- innerWidth
			- _st.padding.left()
			- _st.padding.right()) / 2);
	if (_fullWidthOverride < 0) {
		textLeft = -_fullWidthOverride / 2;
	}
	if (!_st.icon.empty() && _st.iconPosition.x() < 0) {
		textLeft += _st.icon.width() - _st.iconPosition.x();
	}
	const auto iconLeft = (_st.iconPosition.x() >= 0)
		? _st.iconPosition.x()
		: (textLeft + _st.iconPosition.x() - _st.icon.width());
	const auto iconTop = (_st.iconPosition.y() >= 0)
		? _st.iconPosition.y()
		: (textTop + _st.iconPosition.y());
	const auto widthForText = std::max(innerWidth - addedWidth(), 0);
	if (!_text.isEmpty()) {
		if (_textFgOverride) {
			p.setPen(*_textFgOverride);
		} else {
			p.setPen((over || down) ? _st.textFgOver : _st.textFg);
		}
		auto local = st::defaultTextPalette;
		local.linkFg = (over || down)
			? _st.numbersTextFgOver
			: _st.numbersTextFg;
		_text.draw(p, {
			.position = { textLeft, textTop },
			.availableWidth = widthForText,
			.palette = &local,
			.elisionLines = 1,
		});
	}
	if (_numbers) {
		textLeft += widthForText + (widthForText ? _st.numbersSkip : 0);
		p.setPen((over || down) ? _st.numbersTextFgOver : _st.numbersTextFg);
		_numbers->paint(p, textLeft, textTop, width());
	}
	if (!_st.icon.empty()) {
		const auto &current = _iconOverride
			? *_iconOverride
			: ((over || down) && !_st.iconOver.empty())
			? _st.iconOver
			: _st.icon;
		current.paint(p, QPoint(iconLeft, iconTop), width());
	}
}

QImage RoundButton::prepareRippleMask() const {
	auto innerWidth = contentWidth();
	auto rounded = style::rtlrect(rect().marginsRemoved(_st.padding), width());
	if (_fullWidthOverride < 0) {
		rounded = QRect(0, rounded.top(), innerWidth - _fullWidthOverride, rounded.height());
	}
	if (_fullRadius) {
		return RippleAnimation::RoundRectMask(
			rounded.size(),
			rounded.height() / 2);
	} else if (_cornerRadii) {
		const auto &r = *_cornerRadii;
		return RippleAnimation::MaskByDrawer(rounded.size(), false, [&](
				QPainter &p) {
			p.drawPath(
				ComplexRoundedRectPath(
					Rect(rounded.size()),
					r[0],
					r[1],
					r[2],
					r[3]));
		});
	}
	return RippleAnimation::RoundRectMask(
		rounded.size(),
		_st.radius ? _st.radius : st::buttonRadius);
}

QPoint RoundButton::prepareRippleStartPosition() const {
	return mapFromGlobal(QCursor::pos()) - QPoint(_st.padding.left(), _st.padding.top());
}

RoundButton::~RoundButton() = default;

IconButton::IconButton(QWidget *parent, const style::IconButton &st) : RippleButton(parent, st.ripple)
, _st(st) {
	resize(_st.width, _st.height);
}

const style::IconButton &IconButton::st() const {
	return _st;
}

void IconButton::setIconOverride(const style::icon *iconOverride, const style::icon *iconOverOverride) {
	_iconOverride = iconOverride;
	_iconOverrideOver = iconOverOverride;
	update();
}

void IconButton::setIconColorOverride(std::optional<QColor> colorOverride) {
	_iconColorOverride = colorOverride;
	update();
}

void IconButton::setRippleColorOverride(const style::color *colorOverride) {
	_rippleColorOverride = colorOverride;
}

float64 IconButton::iconOverOpacity() const {
	return (isDown() || forceRippled())
		? 1.
		: _a_over.value(isOver() ? 1. : 0.);
}

void IconButton::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);

	paintRipple(p, _st.rippleAreaPosition, _rippleColorOverride ? &(*_rippleColorOverride)->c : nullptr);

	const auto overIconOpacity = iconOverOpacity();
	const auto overIcon = [&] {
		if (_iconOverrideOver) {
			return _iconOverrideOver;
		} else if (!_st.iconOver.empty()) {
			return &_st.iconOver;
		} else if (_iconOverride) {
			return _iconOverride;
		}
		return &_st.icon;
	};
	const auto justIcon = [&] {
		if (_iconOverride) {
			return _iconOverride;
		}
		return &_st.icon;
	};
	const auto icon = (overIconOpacity == 1.) ? overIcon() : justIcon();
	auto position = _st.iconPosition;
	if (position.x() < 0) {
		position.setX((width() - icon->width()) / 2);
	}
	if (position.y() < 0) {
		position.setY((height() - icon->height()) / 2);
	}
	if (_iconColorOverride) {
		icon->paint(p, position, width(), *_iconColorOverride);
	} else {
		icon->paint(p, position, width());
	}
	if (overIconOpacity > 0. && overIconOpacity < 1.) {
		const auto iconOver = overIcon();
		if (iconOver != icon) {
			p.setOpacity(overIconOpacity);
			if (_iconColorOverride) {
				iconOver->paint(p, position, width(), *_iconColorOverride);
			} else {
				iconOver->paint(p, position, width());
			}
		}
	}
}

void IconButton::onStateChanged(State was, StateChangeSource source) {
	RippleButton::onStateChanged(was, source);

	auto over = isOver();
	auto wasOver = static_cast<bool>(was & StateFlag::Over);
	if (over != wasOver) {
		if (_st.duration) {
			auto from = over ? 0. : 1.;
			auto to = over ? 1. : 0.;
			_a_over.start([this] { update(); }, from, to, _st.duration);
		} else {
			update();
		}
	}
}

QPoint IconButton::prepareRippleStartPosition() const {
	auto result = mapFromGlobal(QCursor::pos())
		- _st.rippleAreaPosition;
	auto rect = QRect(0, 0, _st.rippleAreaSize, _st.rippleAreaSize);
	return rect.contains(result)
		? result
		: DisabledRippleStartPosition();
}

QImage IconButton::prepareRippleMask() const {
	return RippleAnimation::EllipseMask(QSize(_st.rippleAreaSize, _st.rippleAreaSize));
}

CrossButton::CrossButton(QWidget *parent, const style::CrossButton &st) : RippleButton(parent, st.ripple)
, _st(st)
, _loadingAnimation([=](crl::time now) { return loadingCallback(now); }) {
	resize(_st.width, _st.height);
	setCursor(style::cur_pointer);
	setVisible(false);
}

bool CrossButton::loadingCallback(crl::time now) {
	const auto result = !stopLoadingAnimation(now);
	if (!result || !anim::Disabled()) {
		update();
	}
	return result;
}

void CrossButton::toggle(bool visible, anim::type animated) {
	if (_shown != visible) {
		_shown = visible;
		if (animated == anim::type::normal) {
			if (isHidden()) {
				setVisible(true);
			}
			_showAnimation.start(
				[=] { animationCallback(); },
				_shown ? 0. : 1.,
				_shown ? 1. : 0.,
				_st.duration);
		}
	}
	if (animated == anim::type::instant) {
		finishAnimating();
	}
}

void CrossButton::animationCallback() {
	update();
	if (!_showAnimation.animating()) {
		setVisible(_shown);
	}
}

void CrossButton::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);

	auto over = isOver();
	auto shown = _showAnimation.value(_shown ? 1. : 0.);
	p.setOpacity(shown);

	paintRipple(p, _st.crossPosition);

	auto loading = 0.;
	if (_loadingAnimation.animating()) {
		const auto now = crl::now();
		if (stopLoadingAnimation(now)) {
			_loadingAnimation.stop();
		} else if (anim::Disabled()) {
			CrossAnimation::paintStaticLoading(
				p,
				_st.cross,
				over ? _st.crossFgOver : _st.crossFg,
				_st.crossPosition.x(),
				_st.crossPosition.y(),
				width(),
				shown);
			return;
		} else {
			loading = ((now - _loadingAnimation.started())
				% _st.loadingPeriod) / float64(_st.loadingPeriod);
		}
	}
	CrossAnimation::paint(
		p,
		_st.cross,
		over ? _st.crossFgOver : _st.crossFg,
		_st.crossPosition.x(),
		_st.crossPosition.y(),
		width(),
		shown,
		loading);
}

bool CrossButton::stopLoadingAnimation(crl::time now) {
	if (!_loadingStopMs) {
		return false;
	}
	const auto stopPeriod = (_loadingStopMs - _loadingAnimation.started())
		/ _st.loadingPeriod;
	const auto currentPeriod = (now - _loadingAnimation.started())
		/ _st.loadingPeriod;
	if (currentPeriod != stopPeriod) {
		Assert(currentPeriod > stopPeriod);
		return true;
	}
	return false;
}

void CrossButton::setLoadingAnimation(bool enabled) {
	if (enabled) {
		_loadingStopMs = 0;
		if (!_loadingAnimation.animating()) {
			_loadingAnimation.start();
		}
	} else if (_loadingAnimation.animating()) {
		_loadingStopMs = crl::now();
		if (!((_loadingStopMs - _loadingAnimation.started())
			% _st.loadingPeriod)) {
			_loadingAnimation.stop();
		}
	}
	if (anim::Disabled()) {
		update();
	}
}

void CrossButton::onStateChanged(State was, StateChangeSource source) {
	RippleButton::onStateChanged(was, source);

	auto over = isOver();
	auto wasOver = static_cast<bool>(was & StateFlag::Over);
	if (over != wasOver) {
		update();
	}
}

QPoint CrossButton::prepareRippleStartPosition() const {
	return mapFromGlobal(QCursor::pos()) - _st.crossPosition;
}

QImage CrossButton::prepareRippleMask() const {
	return RippleAnimation::EllipseMask(QSize(_st.cross.size, _st.cross.size));
}

SettingsButton::SettingsButton(
	QWidget *parent,
	rpl::producer<QString> &&text,
	const style::SettingsButton &st)
: SettingsButton(parent, std::move(text) | rpl::map([=](QString &&text) {
	return TextWithEntities{ std::move(text) };
}), st) {
}

SettingsButton::SettingsButton(
	QWidget *parent,
	rpl::producer<TextWithEntities> &&text,
	const style::SettingsButton &st,
	const Text::MarkedContext &context)
: RippleButton(parent, st.ripple)
, _st(st)
, _padding(_st.padding)
, _context(context) {
	std::move(
		text
	) | rpl::on_next([this](TextWithEntities &&value) {
		setText(std::move(value));
	}, lifetime());
}

SettingsButton::SettingsButton(
	QWidget *parent,
	std::nullptr_t,
	const style::SettingsButton &st)
: RippleButton(parent, st.ripple)
, _st(st)
, _padding(_st.padding) {
}

SettingsButton::~SettingsButton() = default;

void SettingsButton::finishAnimating() {
	if (_toggle) {
		_toggle->finishAnimating();
	}
	Ui::RippleButton::finishAnimating();
}

SettingsButton *SettingsButton::toggleOn(
		rpl::producer<bool> &&toggled,
		bool ignoreClick) {
	Expects(_toggle == nullptr);

	_toggle = std::make_unique<Ui::ToggleView>(
		isOver() ? _st.toggleOver : _st.toggle,
		false,
		[this] { rtlupdate(toggleRect()); });
	if (!ignoreClick) {
		addClickHandler([this] {
			_toggle->setChecked(!_toggle->checked(), anim::type::normal);
		});
	}
	std::move(
		toggled
	) | rpl::on_next([this](bool toggled) {
		_toggle->setChecked(toggled, anim::type::normal);
	}, lifetime());
	_toggle->checkedChanges() | rpl::on_next([this] {
		accessibilityStateChanged({ .checked = true });
	}, lifetime());
	_toggle->finishAnimating();
	if (_allowTextLines != 1) {
		resizeToWidth(widthNoMargins());
	}
	return this;
}

bool SettingsButton::toggled() const {
	return _toggle ? _toggle->checked() : false;
}

AccessibilityState SettingsButton::accessibilityState() const {
	if (!_toggle) {
		return {};
	}
	return { .checkable = true, .checked = _toggle->checked() };
}

void SettingsButton::setToggleLocked(bool locked) {
	if (_toggle) {
		_toggle->setLocked(locked);
	}
}

rpl::producer<bool> SettingsButton::toggledChanges() const {
	if (_toggle) {
		return _toggle->checkedChanges();
	}
	return nullptr;
}

rpl::producer<bool> SettingsButton::toggledValue() const {
	if (_toggle) {
		return _toggle->checkedValue();
	}
	return nullptr;
}

void SettingsButton::setColorOverride(
		std::optional<QColor> textColorOverride) {
	_textColorOverride = textColorOverride;
	update();
}

void SettingsButton::setPaddingOverride(style::margins padding) {
	_padding = padding;
	resizeToWidth(widthNoMargins());
}

void SettingsButton::setAllowTextLines(int lines) {
	const auto wrapChanged = ((_allowTextLines == 1) != (lines == 1));
	_allowTextLines = lines;
	if (wrapChanged) {
		// An export of _text would lose colorized parts and custom objects.
		auto source = _textSource;
		setText(std::move(source));
	}
	resizeToWidth(widthNoMargins());
	update();
}

const style::SettingsButton &SettingsButton::st() const {
	return _st;
}

int SettingsButton::fullTextWidth() const {
	return _text.maxWidth();
}

int GroupedNeighbourDebug(not_null<QWidget*> self, bool above) {
	return GroupedNeighbourOverlap(self, above);
}

bool GroupedItemDebug(not_null<QWidget*> self) {
	return IsGroupedItem(self);
}

QPainterPath PaintGroupedRow(
		QPainter &p,
		not_null<QWidget*> self,
		QColor base,
		float64 over) {
	const auto inset = style::ConvertScale(10);
	const auto gap = std::max(style::ConvertScale(1), 1);
	const auto rp = dynamic_cast<RpWidget*>(self.get());
	const auto extra = rp ? rp->getMargins() : QMargins();
	const auto width = self->width() - extra.left() - extra.right();
	const auto height = self->height();
	const auto above = GroupedNeighbourOverlap(self, true);
	const auto below = GroupedNeighbourOverlap(self, false);
	const auto prev = (above >= 0);
	const auto next = (below >= 0);
	const auto topCut = prev ? (above / 2 + gap) : extra.top();
	const auto bottomCut = next ? (below - below / 2) : extra.bottom();
	const auto big = style::ConvertScale(18.);
	const auto small = style::ConvertScale(4.);
	const auto card = QRectF(
		extra.left() + inset,
		topCut,
		width - 2 * inset,
		height - topCut - bottomCut);
	const auto path = GroupedPath(
		card,
		prev ? small : big,
		next ? small : big);
	auto hq = PainterHighQualityEnabler(p);
	p.fillPath(
		path,
		GroupedMix(base, st::windowFg->c, 0.055 + 0.035 * over));
	return path;
}

void MarkMd3StackHost(not_null<QWidget*> host) {
	host->setProperty("md3StackHost", true);
}

void MarkMd3StackBar(not_null<QWidget*> bar) {
	bar->setProperty("md3StackBar", true);
}

void MarkMd3StackGlass(not_null<QWidget*> host, bool glass) {
	if (host->property("md3StackGlass").toBool() != glass) {
		host->setProperty("md3StackGlass", glass);
		Md3StackRefresh(host);
	}
}

QColor Md3PlaqueBg(QColor base) {
	return GroupedMix(base, st::windowFg->c, 0.055);
}

QColor Md3PlaqueOutline(QColor base) {
	return GroupedMix(base, st::windowFg->c, 0.16);
}

QPainterPath PaintMd3StackPlaque(
		QPainter &p,
		not_null<QWidget*> self,
		QRectF plaque,
		float64 radius,
		QColor base,
		bool opaque) {
	MarkMd3StackBar(self);
	auto host = self->parentWidget();
	while (host && !host->property("md3StackHost").toBool()) {
		host = host->parentWidget();
	}
	auto prev = false;
	auto next = false;
	const auto visible = [&](not_null<QWidget*> widget) {
		auto result = QRect(widget->mapTo(host, QPoint()), widget->size());
		if (const auto parent = widget->parentWidget(); parent != host) {
			result = result.intersected(
				QRect(parent->mapTo(host, QPoint()), parent->size()));
		}
		return result;
	};
	if (host) {
		const auto mine = visible(self);
		const auto tolerance = std::max(style::ConvertScale(2), 2);
		for (const auto other : host->findChildren<QWidget*>()) {
			if (other == self.get()
				|| !other->property("md3StackBar").toBool()
				|| !other->isVisibleTo(host)) {
				continue;
			}
			const auto r = visible(other);
			if (r.isEmpty() || std::abs(r.x() - mine.x()) > tolerance) {
				continue;
			}
			if (std::abs(r.y() + r.height() - mine.y()) <= tolerance) {
				prev = true;
			}
			if (std::abs(mine.y() + mine.height() - r.y()) <= tolerance) {
				next = true;
			}
		}
	}
	auto rect = plaque;
	if (prev) {
		rect.setTop(0.);
	}
	if (next) {
		rect.setBottom(self->height());
	}
	const auto limited = std::min(radius, rect.height() / 2.);
	const auto top = prev ? 0. : limited;
	const auto bottom = next ? 0. : limited;
	const auto path = GroupedPath(rect, top, bottom);
	const auto line = std::max(style::ConvertScale(1), 1);
	const auto outline = Md3PlaqueOutline(base);
	if (opaque || !host || !host->property("md3StackGlass").toBool()) {
		auto hq = PainterHighQualityEnabler(p);
		p.fillPath(path, Md3PlaqueBg(base));
		const auto half = line / 2.;
		const auto border = rect.adjusted(
			half,
			prev ? (-2. * line) : half,
			-half,
			next ? (2. * line) : -half);
		p.strokePath(
			GroupedPath(
				border,
				std::max(top - half, 0.),
				std::max(bottom - half, 0.)),
			QPen(outline, line));
	}
	if (prev) {
		p.fillRect(
			QRectF(rect.left() + line, 0., rect.width() - 2 * line, line),
			outline);
	}
	return path;
}

void SetMd3Panel(not_null<QWidget*> widget, Md3Panel panel) {
	widget->setProperty("md3PanelMargins", QVariant::fromValue(panel.margins));
	widget->setProperty("md3PanelRadius", panel.radius);
}

std::optional<Md3Panel> LookupMd3Panel(not_null<const QWidget*> widget) {
	const auto radius = widget->property("md3PanelRadius");
	return radius.isValid()
		? Md3Panel{
			widget->property("md3PanelMargins").value<QMargins>(),
			radius.toInt(),
		}
		: std::optional<Md3Panel>();
}

bool InMd3Glass(not_null<const QWidget*> widget) {
	for (auto i = widget->parentWidget(); i; i = i->parentWidget()) {
		if (i->property("md3StackGlass").toBool()) {
			return true;
		}
	}
	return false;
}

int Md3PillHeight(const style::FlatButton &st) {
	return st.height + ((st.exdRadius > 0 && style::Md3Floating())
		? (2 * style::ConvertScale(4))
		: 0);
}

void PaintMd3Pill(
		QPainter &p,
		not_null<const QWidget*> widget,
		QRect pill,
		int radius,
		QColor base,
		bool over) {
	auto hq = PainterHighQualityEnabler(p);
	if (!InMd3Glass(widget)) {
		const auto line = std::max(style::ConvertScale(1), 1);
		const auto half = line / 2.;
		p.setPen(Qt::NoPen);
		p.setBrush(Md3PlaqueBg(base));
		p.drawRoundedRect(pill, radius, radius);
		p.setPen(QPen(Md3PlaqueOutline(base), line));
		p.setBrush(Qt::NoBrush);
		p.drawRoundedRect(
			QRectF(pill).marginsRemoved({ half, half, half, half }),
			radius - half,
			radius - half);
	}
	if (over) {
		auto color = st::windowFg->c;
		color.setAlphaF(0.06);
		p.setPen(Qt::NoPen);
		p.setBrush(color);
		p.drawRoundedRect(pill, radius, radius);
	}
}

void Md3StackRefresh(not_null<QWidget*> host) {
	for (const auto child : host->findChildren<QWidget*>()) {
		if (child->property("md3StackBar").toBool()) {
			child->update();
		}
	}
}

void FillGroupedWidth(not_null<QWidget*> row) {
	if (const auto checkbox = dynamic_cast<Checkbox*>(row.get())) {
		checkbox->setProperty("md3GroupedFill", true);
		checkbox->setNaturalWidth(-1);
	}
	for (const auto child : row->children()) {
		if (const auto widget = qobject_cast<QWidget*>(child)) {
			FillGroupedWidth(widget);
		}
	}
}

void SetupGroupedRowBackground(not_null<RpWidget*> row) {
	if (!style::Md3Grouped()) {
		return;
	}
	row->setProperty("md3GroupedRow", true);
	FillGroupedWidth(row);
	const auto parent = row->parentWidget();
	if (!parent) {
		return;
	}
	const auto back = CreateChild<RpWidget>(parent);
	back->setProperty("md3GroupedRow", true);
	back->setAttribute(Qt::WA_TransparentForMouseEvents);
	back->stackUnder(row);
	row->geometryValue() | rpl::on_next([=](QRect geometry) {
		back->setGeometry(geometry);
		back->update();
	}, back->lifetime());
	row->shownValue() | rpl::on_next([=](bool shown) {
		back->setVisible(shown);
	}, back->lifetime());
	row->events() | rpl::filter([](not_null<QEvent*> e) {
		return (e->type() == QEvent::ParentChange);
	}) | rpl::on_next([=] {
		const auto now = row->parentWidget();
		if (now && back->parentWidget() != now) {
			back->setParent(now);
			back->setGeometry(row->geometry());
			back->setVisible(!row->isHidden());
			back->stackUnder(row);
		}
	}, back->lifetime());
	back->paintRequest() | rpl::on_next([=] {
		auto p = QPainter(back);
		PaintGroupedRow(p, row, st::windowBg->c, false);
	}, back->lifetime());
	QObject::connect(row.get(), &QObject::destroyed, back, [=] {
		delete back;
	});
}

void SetupGroupedRowBackground(
		not_null<RpWidget*> row,
		style::margins extend) {
	if (!style::Md3Grouped()) {
		return;
	}
	const auto parent = row->parentWidget();
	const auto rpParent = dynamic_cast<RpWidget*>(parent);
	if (!rpParent) {
		return;
	}
	FillGroupedWidth(row);
	const auto layout = dynamic_cast<VerticalLayout*>(parent);
	const auto back = CreateChild<RpWidget>(parent);
	back->setProperty("md3GroupedRow", true);
	back->setAttribute(Qt::WA_TransparentForMouseEvents);
	back->stackUnder(row);
	rpl::combine(
		row->geometryValue(),
		rpParent->widthValue()
	) | rpl::on_next([=](QRect geometry, int width) {
		const auto outer = rpParent->getMargins();
		const auto own = row->getMargins();
		const auto cell = layout
			? layout->columnCell(row)
			: QRect(
				outer.left(),
				0,
				width - outer.left() - outer.right(),
				0);
		back->setGeometry(
			cell.x(),
			geometry.y() + own.top() - extend.top(),
			cell.width(),
			(geometry.height()
				- own.top()
				- own.bottom()
				+ extend.top()
				+ extend.bottom()));
		back->update();
	}, back->lifetime());
	row->shownValue() | rpl::on_next([=](bool shown) {
		back->setVisible(shown);
	}, back->lifetime());
	back->paintRequest() | rpl::on_next([=] {
		auto p = QPainter(back);
		PaintGroupedRow(p, back, st::windowBg->c, false);
	}, back->lifetime());
	QObject::connect(row.get(), &QObject::destroyed, back, [=] {
		delete back;
	});
}

void SettingsButton::paintEvent(QPaintEvent *e) {
	auto p = QPainter(this);

	const auto paintOver = (isOver() || isDown()) && !isDisabled();
	const auto overProgress = _exdOverAnimation.value(paintOver ? 1. : 0.);
	const auto inset = style::ConvertScale(10);
	const auto grouped = style::Md3Grouped()
		&& (_st.textBg->c.alpha() == 255)
		&& !property("md3Plain").toBool();
	if (grouped && width() <= inset * 20) {
		paintRipple(p, 0, 0);
	} else if (grouped) {
		const auto path = PaintGroupedRow(
			p,
			this,
			_st.textBg->c,
			overProgress);
		p.save();
		p.setClipPath(path);
		paintRipple(p, 0, 0);
		p.restore();
	} else if (_st.textBg->c.alpha() == 0 && st::menuItemBgRadius > 0) {
		const auto margins = QMargins(
			st::menuItemBgMargins.left() + inset / 2,
			st::menuItemBgMargins.top(),
			st::menuItemBgMargins.right() + inset / 2,
			st::menuItemBgMargins.bottom());
		const auto pill = QRectF(rect().marginsRemoved(margins));
		const auto radius = pill.height() / 2.;
		auto path = QPainterPath();
		path.addRoundedRect(pill, radius, radius);
		if (overProgress > 0.) {
			auto hq = PainterHighQualityEnabler(p);
			p.setOpacity(overProgress);
			p.fillPath(path, _st.textBgOver);
			p.setOpacity(1.);
		}
		p.save();
		p.setClipPath(path);
		paintRipple(p, 0, 0);
		p.restore();
	} else {
		paintBg(p, e->rect(), paintOver);
		paintRipple(p, 0, 0);
	}

	const auto outerw = width();
	paintText(p, paintOver, outerw);

	if (_toggle) {
		paintToggle(p, outerw);
	}
}

void SettingsButton::paintBg(
		QPainter &p,
		const QRect &rect,
		bool over) const {
	p.fillRect(rect, over ? _st.textBgOver : _st.textBg);
}

void SettingsButton::paintText(QPainter &p, bool over, int outerw) const {
	const auto available = textAvailableWidth(outerw);
	if (available <= 0) {
		return;
	}
	p.setPen(_textColorOverride
		? QPen(*_textColorOverride)
		: over
		? _st.textFgOver
		: _st.textFg);
	_text.drawLeftElided(
		p,
		_padding.left(),
		_padding.top(),
		available,
		outerw,
		_allowTextLines);
}

int SettingsButton::textAvailableWidth(int outerw) const {
	return outerw
		- _padding.left()
		- _padding.right()
		- (_toggle ? (_st.toggleSkip + _toggle->getSize().width()) : 0);
}

void SettingsButton::paintToggle(QPainter &p, int outerw) const {
	if (_toggle) {
		auto rect = toggleRect();
		_toggle->paint(p, rect.left(), rect.top(), outerw);
	}
}

QRect SettingsButton::toggleRect() const {
	Expects(_toggle != nullptr);

	auto size = _toggle->getSize();
	auto left = width() - _st.toggleSkip - size.width();
	auto top = (height() - size.height()) / 2;
	return { QPoint(left, top), size };
}

QRect SettingsButton::maybeToggleRect() const {
	return _toggle ? toggleRect() : QRect(0, 0, 0, 0);
}

int SettingsButton::resizeGetHeight(int newWidth) {
	const auto single = _padding.top() + _st.height + _padding.bottom();
	const auto available = textAvailableWidth(newWidth);
	if (_allowTextLines == 1 || available <= 0 || _text.isEmpty()) {
		return single;
	}
	const auto height = _text.countDimensions(Text::SimpleGeometry(
		available,
		_allowTextLines,
		0,
		false)).height;
	return std::max(single, single - _text.lineHeight() + height);
}

void SettingsButton::onStateChanged(
		State was,
		StateChangeSource source) {
	const auto wasDisabled = !!(was & StateFlag::Disabled);
	const auto nowDisabled = isDisabled();
	if (!nowDisabled || !isDown()) {
		RippleButton::onStateChanged(was, source);
	}
	const auto wasOver = (!!(was & StateFlag::Over)
			|| !!(was & StateFlag::Down))
		&& !(was & StateFlag::Disabled);
	const auto nowOver = (isOver() || isDown()) && !nowDisabled;
	if (wasOver != nowOver && style::Md3Enabled()) {
		const auto from = _exdOverAnimation.value(wasOver ? 1. : 0.);
		_exdOverAnimation.start(
			[=] { update(); },
			from,
			nowOver ? 1. : 0.,
			st::exdSettingsHoverDuration,
			anim::easeOutCubic);
	}
	if (_toggle) {
		_toggle->setStyle(isOver() ? _st.toggleOver : _st.toggle);
	}
	if (nowDisabled != wasDisabled) {
		setPointerCursor(!isDisabled());
	}
}

void SettingsButton::setText(TextWithEntities &&text) {
	const auto minResizeWidth = (_allowTextLines == 1) ? kQFixedMax : 1;
	if (_text.minResizeWidth() != minResizeWidth) {
		_text = Text::String(minResizeWidth);
	}
	_textSource = std::move(text);
	_text.setMarkedText(_st.style, _textSource, kMarkupTextOptions, _context);
	accessibilityNameChanged();
	if (_allowTextLines != 1) {
		resizeToWidth(widthNoMargins());
	}
	update();
}

not_null<RippleButton*> CreateSimpleRectButton(
		QWidget *parent,
		const style::RippleAnimation &st) {
	const auto result = CreateChild<SimpleRippleButton>(parent, st);
	result->paintRequest() | rpl::on_next([result] {
		auto p = QPainter(result);
		result->paintRipple(p, 0, 0);
	}, result->lifetime());
	return result;
}

not_null<RippleButton*> CreateSimpleSettingsButton(
		QWidget *parent,
		const style::RippleAnimation &st,
		const style::color &bg) {
	const auto result = CreateChild<SimpleRippleButton>(parent, st);
	result->paintRequest() | rpl::on_next([result, bg] {
		auto p = QPainter(result);
		const auto paintOver = (result->isOver() || result->isDown())
			&& !result->isDisabled();
		if (paintOver) {
			p.fillRect(result->rect(), bg);
		}
		result->paintRipple(p, 0, 0);
	}, result->lifetime());
	return result;
}

not_null<RippleButton*> CreateSimpleCircleButton(
		QWidget *parent,
		const style::RippleAnimation &st) {
	const auto result = CreateChild<SimpleCircleButton>(parent, st);
	result->paintRequest() | rpl::on_next([result] {
		auto p = QPainter(result);
		result->paintRipple(p, 0, 0);
	}, result->lifetime());
	return result;
}

not_null<RippleButton*> CreateSimpleRoundButton(
		QWidget *parent,
		const style::RippleAnimation &st) {
	const auto result = CreateChild<SimpleRoundButton>(parent, st);
	result->paintRequest() | rpl::on_next([result] {
		auto p = QPainter(result);
		result->paintRipple(p, 0, 0);
	}, result->lifetime());
	return result;
}

} // namespace Ui
