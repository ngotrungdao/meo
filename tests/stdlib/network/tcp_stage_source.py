"""Prepare one source unit in memory. Never execute, repeat or advance stages."""
from pathlib import Path

if not __package__:
    import sys
    sys.path.append(str(next(p for p in Path(__file__).resolve().parents if p.name == "tests").parent))

from tests.stdlib.network.tcp_safety import Plan

HEADER = """module tcp_stage;
import std.console { print };
import std.net as net;
exception Unexpected {}
void main() {
"""
LISTEN = '    net.TcpListener s_server = net.listen("127.0.0.1", 0);\n'
PAIR = LISTEN + """    net.TcpStream s_client = net.connectAsync("127.0.0.1", s_server.localPort(), DEADLINE);
    net.TcpStream s_peer = s_server.acceptAsync(DEADLINE);
    s_server.close();
"""
TRANSFER = """    NativeBuffer s_data = new NativeBuffer(SIZE);
    s_data[SIZE - 1] = 71;
    if (s_client.writeAsync(s_data, 0, SIZE, DEADLINE) != SIZE) { throw Unexpected(); }
    s_data[SIZE - 1] = 0;
    int64 v_used = 0;
    while (v_used < SIZE) {
        int64 v_n = s_peer.readAsync(s_data, v_used, SIZE - v_used, DEADLINE);
        if (v_n <= 0) { throw Unexpected(); }
        v_used = v_used + v_n;
    }
    if (s_data[SIZE - 1] != 71) { throw Unexpected(); }
    s_client.close();
    s_peer.close();
"""
TIMEOUT = """    try {
        net.TcpStream s_never = s_server.acceptAsync(DEADLINE);
        throw Unexpected();
    } catch (net.NetworkError v_error) {
        if (v_error.v_operation != "timeout") { throw Unexpected(); }
    }
    s_server.close();
"""
CANCEL = """    Channel<int64> s_ready = new Channel<int64>(1, 8);
    Sender<int64> v_signal = s_ready.sender();
    Receiver<int64> v_wait = s_ready.receiver();
    {
        Task<void> s_child = async {
            try {
BODY
                throw Unexpected();
            } finally {
                v_signal.trySend(-1);
                print("withdraw");
            }
        };
        int64 v_item = 0;
        ReceiveResult<int64> v_delivery1 = v_wait.receive();
        if (v_delivery1.status == ChannelStatus.Received) { v_item = v_delivery1.value; }
        if (v_delivery1.status != ChannelStatus.Received || v_item != 1) { throw Unexpected(); }
    }
    yield();
"""
SIGNAL = "    v_signal.send(1);\n"


def source(plan: Plan):
    plan.validate()
    if plan.stage == "close-wait":
        raise ValueError("Use the C watch probe. V1 direct owners cannot escape to a sibling.")
    if plan.stage == "timeout":
        body = LISTEN + TIMEOUT
    elif plan.stage.startswith("cancel-"):
        operation = LISTEN + SIGNAL + "    net.TcpStream s_idle = s_server.acceptAsync(DEADLINE);"
        if plan.stage == "cancel-read":
            operation = PAIR + "    NativeBuffer s_data = new NativeBuffer(1);\n" + SIGNAL + \
                        "    s_peer.readAsync(s_data, 0, 1, DEADLINE);"
        body = CANCEL.replace("BODY", "\n".join("            " + line for line in operation.splitlines()))
    else:
        body = PAIR + TRANSFER
    # A round is a separate invocation with its own drain and cooldown.
    return HEADER + body.replace("SIZE", str(plan.payload)).replace(
        "DEADLINE", str(plan.deadline_ms)) + '    print("done");\n}\n'
