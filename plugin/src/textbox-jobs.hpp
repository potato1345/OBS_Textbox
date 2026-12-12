/*
 * textbox-jobs.hpp — counter of running background jobs. obs_module_unload waits
 * until it is 0, so no worker thread outlives the unloaded module.
 */

#pragma once

#include <QMetaObject>
#include <QObject>

#include <atomic>
#include <mutex>
#include <utility>

namespace tb_jobs {

// Target for results from worker threads. Workers must not read a QPointer (not
// thread-safe against destruction in the GUI thread: checking and posting were a TOCTOU
// window). post() and detach() exclude each other via the mutex: after detach() nobody
// posts any more, and ~QObject of the target discards events already posted.
class GuiTarget {
public:
	explicit GuiTarget(QObject *obj) : obj_(obj) {}
	GuiTarget(const GuiTarget &) = delete;
	GuiTarget &operator=(const GuiTarget &) = delete;

	// Call in the target's destructor before ~QObject runs.
	void detach()
	{
		std::lock_guard<std::mutex> lk(m_);
		obj_ = nullptr;
	}

	// Runs fn in the GUI thread as long as the target lives; false = already
	// unregistered.
	template<typename F> bool post(F &&fn)
	{
		std::lock_guard<std::mutex> lk(m_);
		if (!obj_)
			return false;
		QMetaObject::invokeMethod(obj_, std::forward<F>(fn), Qt::QueuedConnection);
		return true;
	}

private:
	std::mutex m_;
	QObject *obj_;
};

// Number of running background jobs (defined in textbox-jobs.cpp).
extern std::atomic<int> g_active;

// On unload, waits a bounded time (30 s) until all jobs have finished: they reference
// plugin code that disappears with the DLL.
void wait_for_active_jobs();

} // namespace tb_jobs

// RAII guard that counts running background threads for a clean module shutdown.
struct ActiveJobGuard {
	ActiveJobGuard() { ++tb_jobs::g_active; }
	~ActiveJobGuard() { --tb_jobs::g_active; }
	ActiveJobGuard(const ActiveJobGuard &) = delete;
	ActiveJobGuard &operator=(const ActiveJobGuard &) = delete;
};
