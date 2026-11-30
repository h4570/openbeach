#pragma once

#include <string>
#include <vector>

namespace obl::profile {
class Recorder;
}

namespace obl::test {

bool ExecuteBenchmarkCommand(const std::string& name, const std::vector<std::string>& args);
bool BenchmarkActive();
void FinishBenchmarkScript();

class BenchmarkFrame {
public:
    BenchmarkFrame();
    ~BenchmarkFrame();
    BenchmarkFrame(const BenchmarkFrame&) = delete;
    BenchmarkFrame& operator=(const BenchmarkFrame&) = delete;

private:
    profile::Recorder* m_previous = nullptr;
    bool m_active;
};

} // namespace obl::test
