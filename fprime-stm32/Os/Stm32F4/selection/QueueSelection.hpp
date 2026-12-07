#ifndef CONFIG_QUEUESELECTION_HPP
#define CONFIG_QUEUESELECTION_HPP

#include <fprime-stm32/Os/Stm32F4/Queue.hpp>

namespace Os {
namespace Selected {
using Queue = Stm32::Queue::Stm32Queue;
}
}  // namespace Os

#endif
