#pragma once
#include <SoapySDR/Device.hpp>
#include <cstddef>
namespace qw {
// Device-specific metadata decides whether an adaptive argument is safe to use.
SoapySDR::Stream* setupRxStream(SoapySDR::Device& device,std::size_t channel);
}
