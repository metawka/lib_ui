// This file is part of Desktop App Toolkit,
// a set of libraries for developing nice desktop applications.
//
// For license and copyright information please follow this link:
// https://github.com/desktop-app/legal/blob/master/LEGAL
//
#include "ui/wrap/vertical_layout.h"

#include "ui/ui_utility.h"
#include "styles/palette.h"
#include "ui/effects/animation_value.h"
#include "ui/painter.h"
#include "ui/qt_object_factory.h"
#include "ui/widgets/box_content_divider.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/checkbox.h"
#include "ui/widgets/labels.h"

#include <QAccessible>

#include <array>

namespace Ui {
namespace {

[[nodiscard]] bool InMd3Box(QWidget *widget) {
	for (auto i = widget; i && !i->isWindow(); i = i->parentWidget()) {
		if (i->property("md3BoxRows").toBool()) {
			return true;
		}
	}
	return false;
}

} // namespace


QMargins VerticalLayout::getMargins() const {
	auto result = QMargins();
	if (!_rows.empty()) {
		auto &top = _rows.front();
		auto topMargin = top.widget->getMargins().top();
		result.setTop(
			std::max(topMargin - top.margin.top(), 0));
		auto &bottom = _rows.back();
		auto bottomMargin = bottom.widget->getMargins().bottom();
		result.setBottom(
			std::max(bottomMargin - bottom.margin.bottom(), 0));
		for (auto &row : _rows) {
			auto margins = row.widget->getMargins();
			result.setLeft(std::max(
				margins.left() - row.margin.left(),
				result.left()));
			result.setRight(std::max(
				margins.right() - row.margin.right(),
				result.right()));
		}
	}
	return result;
}

// Columns
void VerticalLayout::SetColumnRole(
		not_null<QWidget*> widget,
		ColumnRole role) {
	widget->setProperty("exdColumnRole", int(role));
}

void VerticalLayout::setColumns(int gap, int minWidth) {
	_columnGap = gap;
	_columnMinWidth = minWidth;
	_columnsFor = 0;
	if (width() > 0) {
		resizeToWidth(width());
	}
}

void VerticalLayout::passColumns(not_null<VerticalLayout*> inner) {
	if (_columnMinWidth > 0) {
		inner->setColumns(_columnGap, _columnMinWidth);
	}
}

QRect VerticalLayout::columnCell(not_null<const QWidget*> widget) const {
	const auto margins = getMargins();
	const auto full = QRect(
		margins.left(),
		0,
		width() - margins.left() - margins.right(),
		height());
	if (!columnsShown(width())) {
		return full;
	}
	const auto count = std::min(_rows.size(), _columnOf.size());
	for (auto i = 0; i != int(count); ++i) {
		if (_rows[i].widget.data() == widget.get()) {
			const auto column = _columnOf[i];
			if (column < 0) {
				return full;
			}
			const auto single = columnWidth(width());
			return QRect(
				margins.left() + column * (single + _columnGap),
				0,
				single - margins.left() - margins.right(),
				height());
		}
	}
	return full;
}

bool VerticalLayout::columnsShown(int outerWidth) const {
	return (_columnMinWidth > 0) && (outerWidth >= _columnMinWidth);
}

int VerticalLayout::columnWidth(int outerWidth) const {
	return (outerWidth - _columnGap) / 2;
}

int VerticalLayout::rowOuterWidth(const Row &row, int outerWidth) const {
	const auto role = row.widget->property("exdColumnRole").toInt();
	return (columnsShown(outerWidth) && role != int(ColumnRole::Full))
		? columnWidth(outerWidth)
		: outerWidth;
}

int VerticalLayout::rowHeight(const Row &row) const {
	const auto margins = row.widget->getMargins();
	return row.margin.top()
		- margins.top()
		+ row.widget->height()
		- margins.bottom()
		+ row.margin.bottom();
}

void VerticalLayout::assignColumns(int outerWidth) {
	const auto count = int(_rows.size());
	if (_columnsFor == outerWidth && int(_columnOf.size()) == count) {
		return;
	}
	const auto role = [&](int index) {
		return ColumnRole(
			_rows[index].widget->property("exdColumnRole").toInt());
	};
	_columnsFor = outerWidth;
	_columnOf.assign(count, 0);
	auto heights = std::array<int, 2>{ 0, 0 };
	auto from = 0;
	const auto place = [&](int till) {
		if (from == till) {
			return;
		}
		auto total = 0;
		for (auto i = from; i != till; ++i) {
			total += rowHeight(_rows[i]);
		}
		const auto column = (heights[1] < heights[0]) ? 1 : 0;
		for (auto i = from; i != till; ++i) {
			_columnOf[i] = column;
		}
		heights[column] += total;
		from = till;
	};
	auto filled = false;
	for (auto i = 0; i != count; ++i) {
		const auto now = role(i);
		if (now == ColumnRole::Full) {
			place(i);
			_columnOf[i] = -1;
			from = i + 1;
			heights = { 0, 0 };
			filled = false;
			continue;
		}
		if (filled && now == ColumnRole::Title) {
			place(i);
			filled = false;
		} else if (filled && now == ColumnRole::Skip) {
			auto next = i + 1;
			while (next != count && role(next) == ColumnRole::Skip) {
				++next;
			}
			if (next != count && role(next) != ColumnRole::About) {
				place(i);
				filled = false;
			}
		}
		if (now != ColumnRole::Skip) {
			filled = true;
		}
	}
	place(count);
}

int VerticalLayout::layoutColumns(int outerWidth) {
	assignColumns(outerWidth);
	const auto margins = getMargins();
	const auto single = columnWidth(outerWidth);
	auto tops = std::array<int, 2>{ margins.top(), margins.top() };
	auto empty = std::array<bool, 2>{ true, true };
	for (auto i = 0; i != int(_rows.size()); ++i) {
		const auto &row = _rows[i];
		const auto column = _columnOf[i];
		if (column < 0) {
			const auto top = std::max(tops[0], tops[1]);
			tops[0] = tops[1] = top
				+ moveChildGetSkip(row, top, outerWidth, margins);
			empty = { true, true };
			continue;
		}
		const auto skip = row.widget->property("exdColumnRole").toInt()
			== int(ColumnRole::Skip);
		const auto height = moveChildGetSkip(
			row,
			tops[column],
			single,
			margins);
		if (column) {
			row.widget->move(
				row.widget->x() + single + _columnGap,
				row.widget->y());
		}
		if (skip && empty[column]) {
			continue;
		}
		empty[column] = false;
		tops[column] += height;
	}
	return std::max(tops[0], tops[1]);
}

void VerticalLayout::setVerticalShift(int index, int shift) {
	Expects(index >= 0 && index < _rows.size());

	auto &row = _rows[index];
	if (const auto delta = shift - row.verticalShift) {
		row.verticalShift = shift;
		row.widget->move(row.widget->x(), row.widget->y() + delta);
		row.widget->update();
	}
}

void VerticalLayout::reorderRows(int oldIndex, int newIndex) {
	Expects(oldIndex >= 0 && oldIndex < _rows.size());
	Expects(newIndex >= 0 && newIndex < _rows.size());
	Expects(!_inResize);

	base::reorder(_rows, oldIndex, newIndex);
	resizeToWidth(width());

	// The accessible (visual) child order changed - tell screen readers. A
	// subclass that exposes an accessibility role (so a custom accessible
	// interface is built for it) reports children in visual order via
	// accessibilityChildWidgets(); see Window::TabListLayout.
	auto event = QAccessibleEvent(this, QAccessible::ObjectReorder);
	QAccessible::updateAccessibility(&event);
}

int VerticalLayout::resizeGetHeight(int newWidth) {
	if (newWidth <= 0) {
		return 0;
	}
	_inResize = true;
	auto guard = gsl::finally([&] { _inResize = false; });

	const auto margins = getMargins();
	const auto outerWidth = margins.left() + newWidth + margins.right();
	auto result = margins.top();
	for (auto &row : _rows) {
		const auto widget = row.widget.data();
		const auto &margin = row.margin;
		const auto available = rowOuterWidth(row, newWidth)
			- margin.left()
			- margin.right();
		if (available > 0) {
			if (row.align == kAlignJustify) {
				widget->resizeToWidth(available);
			} else {
				widget->resizeToNaturalWidth(available);
			}
		}
		if (!columnsShown(newWidth)) {
			result += moveChildGetSkip(row, result, outerWidth, margins);
		}
	}
	if (columnsShown(newWidth)) {
		result = layoutColumns(newWidth);
	}
	return result - margins.top();
}

void VerticalLayout::visibleTopBottomUpdated(
		int visibleTop,
		int visibleBottom) {
	for (auto &row : _rows) {
		setChildVisibleTopBottom(
			row.widget,
			visibleTop,
			visibleBottom);
	}
}

int VerticalLayout::moveChildGetSkip(
		const Row &row,
		int top,
		int outerWidth,
		const style::margins &margins) const {
	const auto align = row.align;
	const auto widget = row.widget.data();
	const auto wmargins = widget->getMargins();
	const auto &margin = row.margin;
	const auto full = margins + margin;
	top += margin.top() + row.verticalShift;
	if (align == kAlignLeft || align == kAlignJustify) {
		widget->moveToLeft(full.left(), top, outerWidth);
	} else if (align == kAlignCenter) {
		const auto available = outerWidth - full.left() - full.right();
		const auto free = available
			- widget->width()
			+ wmargins.left()
			+ wmargins.right();
		widget->moveToLeft(full.left() + (free / 2), top, outerWidth);
	} else if (align == kAlignRight) {
		widget->moveToRight(full.right(), top, outerWidth);
	}
	return margin.top()
		- wmargins.top()
		+ widget->height()
		- wmargins.bottom()
		+ margin.bottom();
}

RpWidget *VerticalLayout::insertChild(
		int atPosition,
		object_ptr<RpWidget> child,
		const style::margins &requestedMargin,
		style::align align) {
	Expects(atPosition >= 0 && atPosition <= _rows.size());
	Expects(!_inResize);

	if (const auto weak = AttachParentChild(this, child)) {
		auto margin = requestedMargin;
		if (style::Md3Grouped()
			&& InMd3Box(this)
			&& dynamic_cast<Checkbox*>(weak)
			&& !(align & Qt::AlignRight)
			&& !weak->property("md3GroupedFill").toBool()) {
			const auto side = style::ConvertScale(20);
			const auto skip = style::ConvertScale(9);
			margin = style::margins(
				std::max(side, margin.left()),
				std::max(skip, margin.top()),
				std::max(side, margin.right()),
				std::max(skip, margin.bottom()));
			SetupGroupedRowBackground(weak, margin);
		} else if (style::Md3Grouped()
			&& InMd3Box(this)
			&& weak->property("exdMd3Field").toBool()
			&& !(align & (Qt::AlignRight | Qt::AlignHCenter))) {
			const auto side = style::ConvertScale(14);
			const auto skip = style::ConvertScale(4);
			const auto limit = style::ConvertScale(8);
			margin = style::margins(
				std::max(margin.left() - side, 0),
				std::max(skip, margin.top()),
				std::max(margin.right() - side, 0),
				std::max(skip, margin.bottom()));
			weak->setProperty("exdMd3Plain", true);
			SetupGroupedRowBackground(weak, style::margins(
				0,
				std::min(margin.top(), limit),
				0,
				std::min(margin.bottom(), limit)));
		}
		const auto converted = (align == style::al_justify)
			? kAlignJustify
			: (align & style::al_left)
			? kAlignLeft
			: (align & style::al_right)
			? kAlignRight
			: kAlignCenter;
		_rows.insert(
			begin(_rows) + atPosition,
			{ std::move(child), margin, 0, converted });

		if (converted != kAlignJustify) {
			subscribeToWidth(weak, margin);
		}

		weak->heightValue(
		) | rpl::on_next_done([=] {
			if (!_inResize) {
				childHeightUpdated(weak);
			}
		}, [=] {
			removeChild(weak);
		}, _rowsLifetime);

		return weak;
	}
	return nullptr;
}

void VerticalLayout::subscribeToWidth(
		not_null<RpWidget*> child,
		const style::margins &margin) {
	child->naturalWidthValue(
	) | rpl::on_next([=](int naturalWidth) {
		setNaturalWidth([&] {
			if (naturalWidth < 0) {
				return -1;
			}
			auto result = -1;
			for (const auto &row : _rows) {
				if (row.align == kAlignJustify) {
					return -1;
				}
				const auto natural = row.widget->naturalWidth();
				if (natural < 0) {
					return -1;
				}
				accumulate_max(
					result,
					row.margin.left() + natural + row.margin.right());
			}
			return result;
		}());

		const auto it = ranges::find_if(_rows, [&](const Row &row) {
			return (row.widget == child.get());
		});
		const auto available = ((it != end(_rows))
			? rowOuterWidth(*it, widthNoMargins())
			: widthNoMargins())
			- margin.left()
			- margin.right();
		if (available > 0) {
			child->resizeToWidth((naturalWidth >= 0)
				? std::min(naturalWidth, available)
				: available);
		}
	}, _rowsLifetime);

	const auto taken = std::exchange(_inResize, true);
	child->widthValue(
	) | rpl::on_next([=] {
		if (!_inResize) {
			childWidthUpdated(child);
		}
	}, _rowsLifetime);
	_inResize = taken;
}

void VerticalLayout::childWidthUpdated(RpWidget *child) {
	const auto it = ranges::find_if(_rows, [child](const Row &row) {
		return (row.widget == child);
	});
	if (it == _rows.end()) {
		return;
	}
	if (columnsShown(width())) {
		if (int(_columnOf.size()) == int(_rows.size())) {
			(void)layoutColumns(width());
		}
		return;
	}
	const auto &row = *it;
	const auto margins = getMargins();
	const auto top = child->y()
		+ child->getMargins().top()
		- row.margin.top()
		- row.verticalShift;
	moveChildGetSkip(row, top, width(), margins);
}

void VerticalLayout::childHeightUpdated(RpWidget *child) {
	auto it = ranges::find_if(_rows, [child](const Row &row) {
		return (row.widget == child);
	});
	if (it == _rows.end()) {
		return;
	}

	const auto width = this->width();
	const auto margins = getMargins();
	if (columnsShown(width)) {
		const auto full = layoutColumns(width);
		resize(width, full + margins.bottom());
		return;
	}
	auto top = [&] {
		if (it == _rows.begin()) {
			return margins.top();
		}
		auto prev = it - 1;
		const auto widget = prev->widget.data();
		return widget->y()
			+ widget->height()
			- widget->getMargins().bottom()
			+ prev->margin.bottom();
	}();
	for (auto end = _rows.end(); it != end; ++it) {
		const auto &row = *it;
		top += moveChildGetSkip(row, top, width, margins);
	}
	resize(width, top + margins.bottom());
}

void VerticalLayout::removeChild(RpWidget *child) {
	auto it = ranges::find_if(_rows, [child](const Row &row) {
		return (row.widget == child);
	});
	auto end = _rows.end();
	if (it == end) {
		return;
	}

	const auto width = this->width();
	const auto margins = getMargins();
	if (columnsShown(width)) {
		it->widget = nullptr;
		_rows.erase(it);
		const auto full = layoutColumns(width);
		resize(width, full + margins.bottom());
		return;
	}
	auto top = [&] {
		if (it == _rows.begin()) {
			return margins.top();
		}
		auto prev = it - 1;
		const auto widget = prev->widget.data();
		return widget->y()
			+ widget->height()
			- widget->getMargins().bottom()
			+ prev->margin.bottom();
	}();
	for (auto next = it + 1; next != end; ++next) {
		const auto &row = *next;
		top += moveChildGetSkip(row, top, width, margins);
	}
	it->widget = nullptr;
	_rows.erase(it);

	resize(width, top + margins.bottom());
}

void VerticalLayout::clear() {
	for (auto &row : base::take(_rows)) {
		delete row.widget.data();
	}
	resize(width(), 0);
}

void VerticalLayout::detachRows() {
	for (auto &row : base::take(_rows)) {
		const auto widget = row.widget.release();
		widget->hide();
	}
	resize(width(), 0);
}

} // namespace Ui
