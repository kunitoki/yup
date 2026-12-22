# ==============================================================================
#
# This file is part of the YUP library.
# Copyright (c) 2026 - kunitoki@gmail.com
#
# YUP is an open source library subject to open-source licensing.
#
# The code included in this file is provided under the terms of the ISC license
# http://www.isc.org/downloads/software-support-policy/isc-license. Permission
# to use, copy, modify, and/or distribute this software for any purpose with or
# without fee is hereby granted provided that the above copyright notice and
# this permission notice appear in all copies.
#
# YUP IS PROVIDED "AS IS" WITHOUT ANY WARRANTY, AND ALL WARRANTIES, WHETHER
# EXPRESSED OR IMPLIED, INCLUDING MERCHANTABILITY AND FITNESS FOR PURPOSE, ARE
# DISCLAIMED.
#
# ==============================================================================

import sys
import threading


def main(module_dir, action):
    sys.path.insert(0, module_dir)
    import yup

    class Transport(yup.ai.MCPTransport):
        def setMessageHandler(self, handler):
            self.handler = handler

        def start(self):
            return True

        def stop(self):
            self.handler = None

    entered = threading.Event()
    resume = threading.Event()
    finished = threading.Event()

    def callback(*args):
        entered.set()
        resume.wait()
        finished.set()
        return "done"

    server = yup.ai.MCPServer()
    tool = yup.ai.MCPToolDefinition()
    tool.name = "wait"
    server.registerTool(tool, callback)
    resource = yup.ai.MCPResourceDefinition()
    resource.uri = "yup://wait"
    server.registerResource(resource, callback)
    assert server.startStdio().wasOk()
    assert entered.wait(5)

    if action != "destroy":
        # The dispatch thread will release the last copy instead of the server destructor.
        server.unregisterTool("wait")
        server.unregisterResource("yup://wait")
    del callback

    # Keep the GIL until shutdown while the stdio reader holds its delivery lock.
    sys.setswitchinterval(30)
    resume.set()
    if action == "destroy":
        del server
    elif action == "stop":
        server.stop()
        assert not server.isRunning()
    else:
        if action == "custom":
            result = server.start(Transport())
        elif action == "http":
            result = server.startHttp(0)
        else:
            result = server.startStdio()
        assert result.wasOk(), result.getErrorMessage()
        assert server.isRunning()
        server.stop()
    assert finished.is_set()


if __name__ == "__main__":
    main(*sys.argv[1:])
