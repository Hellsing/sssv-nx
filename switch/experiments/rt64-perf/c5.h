#pragma once

#include <string>

/**
 * C5 descriptor/resource lifetime churn.
 *
 * Always runs 10 warm-up and 100 regular iterations. `iterations` may name
 * "1000" to continue to the full staged budget. Stops on the first failed
 * Vulkan operation; a hang is bounded by the harness timeout. Returns true
 * when every executed iteration completed and cleaned up.
 */
bool c5_run(const std::string &iterations);
