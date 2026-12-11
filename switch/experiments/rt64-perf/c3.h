#pragma once

#include <string>

/**
 * C3 pipeline-cache feasibility.
 *
 * `scenario` is A (no application cache), B (empty application cache),
 * C (populated in-memory cache, repeated destroy/recreate) or D (persisted
 * cache bytes from a preceding run). `cache_write` persists the produced cache
 * after a B run. Returns false only for a setup/creation failure that makes the
 * measurement meaningless; probe_failures() carries the detailed record.
 */
bool c3_run(const std::string &scenario, bool cache_write,
            const std::string &run_id);
