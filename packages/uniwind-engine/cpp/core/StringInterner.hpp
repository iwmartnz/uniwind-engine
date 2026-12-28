#pragma once

#include "Types.hpp"
#include <mutex>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace uniwind::engine {

// Fast thread-safe string interner mapping class names, prop names, themes, and variables
// to compact uint32_t SymbolIds. Eliminates string allocations on all ShadowTree hot paths.
class StringInterner {
public:
    StringInterner() {
        // Reserve index 0 for kInvalidSymbol ("")
        idToString_.emplace_back("");
    }

    SymbolId intern(std::string_view str) {
        if (str.empty()) {
            return kInvalidSymbol;
        }

        const uint64_t hash = fnv1a64(str);
        {
            std::shared_lock lock(mutex_);
            auto it = hashToIds_.find(hash);
            if (it != hashToIds_.end()) {
                for (SymbolId id : it->second) {
                    if (idToString_[id] == str) {
                        return id;
                    }
                }
            }
        }

        std::unique_lock lock(mutex_);
        auto& bucket = hashToIds_[hash];
        for (SymbolId id : bucket) {
            if (idToString_[id] == str) {
                return id;
            }
        }

        const SymbolId newId = static_cast<SymbolId>(idToString_.size());
        idToString_.emplace_back(str);
        bucket.push_back(newId);
        return newId;
    }

    SymbolId find(std::string_view str) const {
        if (str.empty()) {
            return kInvalidSymbol;
        }
        const uint64_t hash = fnv1a64(str);
        std::shared_lock lock(mutex_);
        auto it = hashToIds_.find(hash);
        if (it == hashToIds_.end()) {
            return kInvalidSymbol;
        }
        for (SymbolId id : it->second) {
            if (idToString_[id] == str) {
                return id;
            }
        }
        return kInvalidSymbol;
    }

    std::string_view resolve(SymbolId id) const {
        std::shared_lock lock(mutex_);
        if (id >= idToString_.size()) {
            return {};
        }
        return idToString_[id];
    }

    size_t size() const {
        std::shared_lock lock(mutex_);
        return idToString_.size();
    }

    static constexpr uint64_t fnv1a64(std::string_view sv) noexcept {
        uint64_t h = 14695981039346656037ULL;
        for (unsigned char c : sv) {
            h ^= c;
            h *= 1099511628211ULL;
        }
        return h;
    }

private:
    mutable std::shared_mutex mutex_;
    std::vector<std::string> idToString_;
    std::unordered_map<uint64_t, std::vector<SymbolId>> hashToIds_;
};

} // namespace uniwind::engine
