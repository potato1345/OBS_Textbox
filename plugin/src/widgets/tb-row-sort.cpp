/*
 * tb-row-sort.cpp — RowSortAnimator (siehe tb-row-sort.hpp).
 */

#include "tb-row-sort.hpp"

#include "../textbox-dock-logic.hpp"

#include <QLayout>
#include <QVBoxLayout>
#include <QWidget>

#include <cmath>
#include <cstddef>

namespace tb::ui {

RowSortAnimator::RowSortAnimator(QWidget *frame, QVBoxLayout *layout, int first_row)
	: QObject(frame),
	  frame_(frame),
	  layout_(layout),
	  first_(first_row)
{
	timer_.setInterval(16);
	QObject::connect(&timer_, &QTimer::timeout, this, [this]() { tick(); });
}

bool RowSortAnimator::begin(QWidget *handle, double global_y)
{
	snap_all(); // end a running snap immediately
	layout_->activate();
	rows_.clear();
	rel_y_.clear();
	drag_ = -1;
	for (int li = first_; li < layout_->count(); ++li) {
		QLayout *rl = layout_->itemAt(li) ? layout_->itemAt(li)->layout() : nullptr;
		if (!rl)
			continue;
		Row r;
		r.lay = rl;
		const QRect g = rl->geometry();
		r.base_top = g.top();
		r.h = g.height();
		for (int k = 0; k < rl->count(); ++k)
			if (QWidget *w = rl->itemAt(k)->widget()) {
				r.ws.push_back(w);
				rel_y_[w] = w->y() - g.top();
			}
		if (rl->indexOf(handle) >= 0)
			drag_ = int(rows_.size());
		rows_.push_back(r);
	}
	if (drag_ < 0 || rows_.size() < 2) {
		rows_.clear();
		return false;
	}
	spacing_ = layout_->spacing();
	press_y_ = global_y;
	target_ = drag_;
	active_ = true;
	for (QWidget *w : rows_[drag_].ws)
		w->raise(); // the dragged row lies above the others
	clock_.start();
	timer_.start();
	return true;
}

void RowSortAnimator::move(double global_y)
{
	if (!active_)
		return;
	std::vector<tb::logic::SortRow> spans;
	spans.reserve(rows_.size());
	for (const Row &r : rows_)
		spans.push_back({r.base_top, r.h});
	Row &d = rows_[drag_];
	const double dy = tb::logic::sort_clamp_offset(spans, drag_, global_y - press_y_);
	d.cur = d.from = d.to = dy;
	const double top_now = d.base_top + dy;
	const double bottom_now = top_now + d.h;
	const int target = tb::logic::sort_target_slot(spans, drag_, top_now, bottom_now);
	if (target != target_) {
		target_ = target;
		const std::vector<double> offsets = tb::logic::sort_slot_offsets(spans, order_for(target_), spacing_);
		const qint64 now = clock_.elapsed();
		for (int idx = 0; idx < int(rows_.size()); ++idx) {
			if (idx == drag_)
				continue;
			Row &r = rows_[idx];
			const double to = offsets[static_cast<std::size_t>(idx)];
			if (to != r.to) {
				r.from = r.cur;
				r.to = to;
				r.t0 = now;
			}
		}
	}
	apply();
}

void RowSortAnimator::finish(const std::function<void(int)> &commit)
{
	if (!active_)
		return;
	active_ = false;
	std::unordered_map<QLayout *, double> shown;
	for (const Row &r : rows_)
		if (r.lay)
			shown[r.lay.data()] = r.base_top + r.cur;
	const int from = drag_;
	const int to = target_;
	if (to != from && commit)
		commit(to);
	layout_->activate(); // set new slots immediately
	const qint64 now = clock_.elapsed();
	std::vector<Row> next;
	for (int li = first_; li < layout_->count(); ++li) {
		QLayout *rl = layout_->itemAt(li) ? layout_->itemAt(li)->layout() : nullptr;
		if (!rl)
			continue;
		Row r;
		r.lay = rl;
		r.base_top = rl->geometry().top();
		r.h = rl->geometry().height();
		for (int k = 0; k < rl->count(); ++k)
			if (QWidget *w = rl->itemAt(k)->widget())
				r.ws.push_back(w);
		auto it = shown.find(rl);
		r.from = r.cur = it != shown.end() ? it->second - r.base_top : 0.0;
		r.to = 0.0;
		r.t0 = now;
		next.push_back(r);
	}
	rows_ = std::move(next);
	drag_ = -1;
	apply();
	if (!timer_.isActive())
		timer_.start();
}

void RowSortAnimator::cancel()
{
	if (!active_)
		return;
	active_ = false;
	const qint64 now = clock_.elapsed();
	for (Row &r : rows_) {
		r.from = r.cur;
		r.to = 0.0;
		r.t0 = now;
	}
	drag_ = -1;
	apply();
	if (!timer_.isActive())
		timer_.start();
}

std::vector<int> RowSortAnimator::order_for(int target) const
{
	return tb::logic::sort_order_for(int(rows_.size()), drag_, target);
}

void RowSortAnimator::tick()
{
	const qint64 now = clock_.elapsed();
	bool running = active_;
	for (int i = 0; i < int(rows_.size()); ++i) {
		Row &r = rows_[i];
		if (i == drag_)
			continue;
		const double t = double(now - r.t0) / 140.0;
		const double e = t >= 1.0 ? 1.0 : 1.0 - std::pow(1.0 - t, 3.0); // ease-out cubic
		r.cur = r.from + (r.to - r.from) * e;
		if (t < 1.0)
			running = true;
	}
	apply();
	if (!running) {
		timer_.stop();
		rows_.clear(); // rest state: the layout geometry applies unchanged again
	}
}

void RowSortAnimator::snap_all()
{
	if (rows_.empty())
		return;
	for (Row &r : rows_)
		r.cur = r.from = r.to = 0.0;
	drag_ = -1;
	apply();
	rows_.clear();
	timer_.stop();
}

void RowSortAnimator::apply()
{
	for (const Row &r : rows_) {
		if (!r.lay)
			continue;
		const int top = r.lay->geometry().top() + int(std::lround(r.cur));
		for (QWidget *w : r.ws) {
			if (!w)
				continue;
			auto it = rel_y_.find(w);
			const int rel = it != rel_y_.end() ? it->second : 0;
			if (w->y() != top + rel)
				w->move(w->x(), top + rel);
		}
	}
	frame_->update(); // the continuous handle line follows
}

} // namespace tb::ui
