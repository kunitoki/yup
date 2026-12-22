import json
import subprocess
import sys
from pathlib import Path

import pytest
import yup

#==================================================================================================

def test_server_options_are_exposed():
    options = yup.ai.MCPServerOptions()
    options.serverName = "Python MCP Server"
    options.serverVersion = "2.1"
    options.capabilities.supportsTools = True

    server = yup.ai.MCPServer(options)

    assert not server.isRunning()

#==================================================================================================

def test_server_accepts_python_tool_and_resource_callbacks():
    server = yup.ai.MCPServer()

    tool = yup.ai.MCPToolDefinition()
    tool.name = "echo"
    tool.description = "Echoes text."
    tool.inputSchema = {
        "type": "object",
        "properties": {
            "value": { "type": "string" },
        },
        "required": [ "value" ],
    }

    server.registerTool(tool, lambda arguments: { "echoed": arguments["value"] })

    resource = yup.ai.MCPResourceDefinition()
    resource.uri = "yup://python/status"
    resource.name = "Status"
    resource.description = "Python status."

    server.registerResource(resource, lambda: '{"ok":true}')

    assert not server.isRunning()

#==================================================================================================

@pytest.mark.skipif(yup.__embedded_interpreter__, reason="Requires a standalone Python interpreter and importable yup module")
@pytest.mark.parametrize("action", ["stop", "restart", "destroy", "http", "custom"])
def test_stdio_shutdown_allows_pending_python_dispatch_to_finish(action):
    script = Path(__file__).with_name("mcp_stdio_shutdown.py")
    request = {"jsonrpc": "2.0", "id": 1, "method": "tools/call", "params": {"name": "wait", "arguments": {}}}
    if action == "restart":
        request.update(method="resources/read", params={"uri": "yup://wait"})

    result = subprocess.run(
        [sys.executable, script, Path(yup.__file__).absolute().parent, action],
        input=json.dumps(request) + "\n",
        capture_output=True,
        text=True,
        timeout=15,
    )
    assert result.returncode == 0, result.stderr
    assert "done" in result.stdout

