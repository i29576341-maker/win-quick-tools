#pragma once

#include "core_logic.h"

namespace wqt {

WindowsUpdateStatus QueryWindowsUpdateStatus();
OperationResult DisableWindowsUpdate();
OperationResult EnableWindowsUpdate();

}  // namespace wqt
