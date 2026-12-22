#pragma once
#include <memory>
#include <span>
#include <string>
#include <cstdint>
namespace qw {
inline constexpr const char* nullSink = "null";
inline constexpr const char* defaultSink = "default";
struct AfStatus { std::uint64_t frames=0, dropped=0; std::string error; };
class AfOutput {
public:
    explicit AfOutput(std::string sink);
    ~AfOutput();
    void enqueue(std::span<const float> samples, float volume);
    AfStatus status() const;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
