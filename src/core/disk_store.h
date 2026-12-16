#pragma once
#include <atomic>
#include <cstddef>
#include <string>

namespace jsp {

class DiskStore {
public:
    DiskStore(std::string dir, std::string extension, std::size_t files);
    bool read(const std::string& key, std::string& payload) const;
    void write(const std::string& key, const std::string& payload);
    std::string file_for(const std::string& key) const;

private:
    void prune();
    std::string m_dir, m_extension;
    std::size_t m_files;
    std::atomic<std::size_t> m_writes{ 0 };
};

}
