#pragma once

// Precompiled Header (PCH) for @internal/uniwind-engine
// Keeps standard library, concurrency, and Fabric/Nitro headers pre-parsed
// across translation units for fast incremental & clean builds on iOS, Android, and host.

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

#if defined(REACT_NATIVE_FABRIC) && __has_include(<react/renderer/uimanager/UIManagerCommitHook.h>)
#include <react/renderer/core/Props.h>
#include <react/renderer/core/ShadowNode.h>
#include <react/renderer/core/ShadowNodeFamily.h>
#include <react/renderer/mounting/ShadowTree.h>
#include <react/renderer/uimanager/UIManager.h>
#include <react/renderer/uimanager/UIManagerCommitHook.h>
#include <folly/dynamic.h>
#define UNIWIND_HAS_FABRIC_HEADERS 1
#else
#define UNIWIND_HAS_FABRIC_HEADERS 0
#endif
