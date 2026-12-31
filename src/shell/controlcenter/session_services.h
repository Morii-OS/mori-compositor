// Copyright 2026 Reion Wong <reionwong@gmail.com>
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef CUTEFISH_SHELL_CONTROLCENTER_SESSION_SERVICES_H_
#define CUTEFISH_SHELL_CONTROLCENTER_SESSION_SERVICES_H_

#include <memory>

#include "shell/controlcenter/control_center_services.h"

namespace cutefish::shell {

class MenuBar;
class NotificationSettings;
class ScreenCapture;
class Shell;

// `notifications` and `capture` may be null: a control the session has no
// service for is left out of the panel rather than drawn dead.
std::unique_ptr<ControlCenterServices> createSessionServices(Shell *shell, MenuBar &menuBar,
                                                             NotificationSettings *notifications,
                                                             ScreenCapture *capture);

} // namespace cutefish::shell

#endif // CUTEFISH_SHELL_CONTROLCENTER_SESSION_SERVICES_H_
