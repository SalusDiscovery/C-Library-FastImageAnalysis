#pragma once

#include "fia/tools/result.hpp"
#include "fia/tools/types.hpp"

#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace fia {

struct FrameMeta {
    uint64_t frame_index = 0;
    double timestamp_ms = 0.0;
};

// Base interface implemented by every specialized algorithm in `computers/`.
class IComputer {
public:
    virtual ~IComputer() = default;

    virtual std::string id() const = 0;
    virtual std::string version() const = 0;

    // Hot-reloadable JSON configuration. Returns false and populates error_out on invalid config.
    virtual bool configure(std::string_view json_config, std::string& error_out) = 0;

    // Transform one oriented video/image frame into a universal ResultPacket.
    virtual ResultPacket compute(const ImageView& frame, const FrameMeta& meta = {}) = 0;

    // Clear temporal tracking/smoothing state between samples or sessions.
    virtual void reset() = 0;
};

// Simple factory registry so WASM bindings and test runners can instantiate any computer by ID.
class ComputerRegistry {
public:
    using FactoryFn = std::function<std::unique_ptr<IComputer>()>;

    static ComputerRegistry& instance() {
        static ComputerRegistry reg;
        return reg;
    }

    void registerComputer(const std::string& id, FactoryFn factory) {
        factories_[id] = std::move(factory);
    }

    std::unique_ptr<IComputer> create(const std::string& id) const {
        auto it = factories_.find(id);
        if (it == factories_.end()) return nullptr;
        return it->second();
    }

    std::vector<std::string> listIds() const {
        std::vector<std::string> ids;
        ids.reserve(factories_.size());
        for (const auto& kv : factories_) ids.push_back(kv.first);
        return ids;
    }

private:
    std::unordered_map<std::string, FactoryFn> factories_;
};

} // namespace fia
