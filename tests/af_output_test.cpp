#include "af_output.hpp"
#include "test_support.hpp"
#include <atomic>
#include <chrono>
#include <thread>
struct Sink : qw::AfSink {
    std::atomic<int>& opened;explicit Sink(std::atomic<int>& n):opened(n){}
    void open(const std::string&,unsigned,const std::function<bool()>&) override {++opened;}
    void poll() override {} std::size_t writableBytes() override {return 4096;}
    void write(std::span<const char>) override {} std::uint64_t underruns() const noexcept override {return 0;}
};
int main() {
    rejects([]{qw::AfOutput invalid(qw::nullSink,3);},"Invalid channel count accepted");
    std::atomic<int> opened=0;qw::AfOutput output(qw::nullSink,2,[&]{return std::make_unique<Sink>(opened);});
    std::vector<float> samples(200,0.2f);output.enqueue(samples,1);check(output.status().frames==100,"AF stereo frame count");
    rejects([&]{output.enqueue(std::span<const float>(samples).first(1),1);},"Incomplete stereo frame accepted");
    output.setSink("mock");for(int i=0;i<100&&opened.load()==0;++i)std::this_thread::sleep_for(std::chrono::milliseconds(5));
    check(opened.load()>0,"AF sink did not open");output.setSink(qw::nullSink);
}
