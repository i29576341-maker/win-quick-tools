#pragma once

#include "core_logic.h"

namespace wqt {

WindowsUpdateStatus QueryWindowsUpdateStatus();
OperationResult DisableWindowsUpdate(WindowsUpdateStatus& after);
OperationResult EnableWindowsUpdate(WindowsUpdateStatus& after);

}  // namespace wqt
