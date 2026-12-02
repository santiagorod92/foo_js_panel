#pragma once
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace jsp {

const char* sample_script();

struct Sample {
    const char* name;
    const char* file;
    const char* source;
};
const std::vector<Sample>& samples();

using SampleHashes = std::map<std::string, unsigned long long>;

enum class SampleCopy { Current, Stale, Edited };

std::string sample_text(const Sample& sample);
unsigned long long sample_hash(std::string_view text);
SampleCopy classify_sample_copy(const Sample& sample, std::string_view content, const SampleHashes& written);
SampleHashes parse_sample_hashes(std::string_view text);
std::string format_sample_hashes(const SampleHashes& hashes);

}
