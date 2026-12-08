#pragma once

#include "core_logic.h"

namespace wqt {

enum class TaskAction { Inspect, Block, Restore };
UpdateTasksSnapshot VisitUpdateTasks(TaskAction action, bool legacy, OperationResult* log);

}  // namespace wqt
