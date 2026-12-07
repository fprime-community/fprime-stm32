#ifndef CONFIG_TASKSELECTION_HPP
#define CONFIG_TASKSELECTION_HPP

#include <fprime-stm32/Os/Stm32H7/Task.hpp>

namespace Os {
namespace Selected {
using Task = Stm32::Task::Stm32Task;
}
}  // namespace Os

#endif
