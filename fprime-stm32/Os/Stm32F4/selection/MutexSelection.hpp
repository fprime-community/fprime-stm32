#ifndef CONFIG_MUTEXSELECTION_HPP
#define CONFIG_MUTEXSELECTION_HPP

#include <fprime-stm32/Os/Stm32F4/Mutex.hpp>

namespace Os {
namespace Selected {
using Mutex = Stm32::Mutex::Stm32Mutex;
}
}  // namespace Os

#endif
