/*
 * textbox-jobs.hpp — Zaehler laufender Hintergrund-Jobs. obs_module_unload wartet,
 * bis er 0 ist, damit kein Worker-Thread das entladene Modul ueberlebt.
 */

#pragma once

#include <atomic>

// Globaler Zähler aktiver Hintergrund-Jobs zur Synchronisation beim Entladen des Plugins
// (definiert in plugin-main.cpp).
extern std::atomic<int> g_active_jobs;

// RAII-Wächter zum Zählen laufender Hintergrund-Threads für den sauberen Modul-Shutdown.
struct ActiveJobGuard {
	ActiveJobGuard() { ++g_active_jobs; }
	~ActiveJobGuard() { --g_active_jobs; }
	ActiveJobGuard(const ActiveJobGuard &) = delete;
	ActiveJobGuard &operator=(const ActiveJobGuard &) = delete;
};
