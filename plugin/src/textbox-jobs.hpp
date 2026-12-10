/*
 * textbox-jobs.hpp — Zaehler laufender Hintergrund-Jobs. obs_module_unload wartet,
 * bis er 0 ist, damit kein Worker-Thread das entladene Modul ueberlebt.
 */

#pragma once

#include <atomic>

namespace tb_jobs {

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
