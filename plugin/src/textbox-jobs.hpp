/*
 * textbox-jobs.hpp — Zaehler laufender Hintergrund-Jobs. obs_module_unload wartet,
 * bis er 0 ist, damit kein Worker-Thread das entladene Modul ueberlebt.
 */

#pragma once

#include <QMetaObject>
#include <QObject>

#include <atomic>
#include <mutex>
#include <utility>

namespace tb_jobs {

// Ziel fuer Ergebnisse aus Worker-Threads. Worker duerfen keinen QPointer lesen
// (nicht thread-sicher gegen die Zerstoerung im GUI-Thread: Pruefen und Posten
// waren ein TOCTOU-Fenster). post() und detach() schliessen sich ueber den Mutex
// aus: nach detach() postet niemand mehr, und bereits gepostete Events verwirft
// ~QObject des Ziels.
class GuiTarget {
public:
	explicit GuiTarget(QObject *obj) : obj_(obj) {}
	GuiTarget(const GuiTarget &) = delete;
	GuiTarget &operator=(const GuiTarget &) = delete;

	// Im Destruktor des Ziels aufrufen, bevor ~QObject laeuft.
	void detach()
	{
		std::lock_guard<std::mutex> lk(m_);
		obj_ = nullptr;
	}

	// Fuehrt fn im GUI-Thread aus, solange das Ziel lebt; false = schon abgemeldet.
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

// Anzahl laufender Hintergrund-Jobs (definiert in textbox-jobs.cpp).
extern std::atomic<int> g_active;

// Wartet beim Entladen begrenzt (30 s), bis alle Jobs beendet sind: sie
// referenzieren Plugin-Code, der mit der DLL verschwindet.
void wait_for_active_jobs();

} // namespace tb_jobs

// RAII-Wächter zum Zählen laufender Hintergrund-Threads für den sauberen Modul-Shutdown.
struct ActiveJobGuard {
	ActiveJobGuard() { ++tb_jobs::g_active; }
	~ActiveJobGuard() { --tb_jobs::g_active; }
	ActiveJobGuard(const ActiveJobGuard &) = delete;
	ActiveJobGuard &operator=(const ActiveJobGuard &) = delete;
};
