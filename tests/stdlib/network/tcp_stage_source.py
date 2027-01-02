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
LISTEN = '    own net.TcpListener server = net.listen("127.0.0.1", 0);\n'
PAIR = LISTEN + """    own net.TcpStream client = net.connectAsync("127.0.0.1", server.localPort(), DEADLINE);
    own net.TcpStream peerOwner = server.acceptAsync(DEADLINE);
    server.close();
"""
TRANSFER = """    own NativeBuffer dataOwner = new NativeBuffer(SIZE);
    dataOwner[SIZE - 1] = 71;
    if (client.writeAsync(dataOwner, 0, SIZE, DEADLINE) != SIZE) { throw Unexpected(); }
    dataOwner[SIZE - 1] = 0;
    int64 used = 0;
    while (used < SIZE) {
        int64 nValue = peerOwner.readAsync(dataOwner, used, SIZE - used, DEADLINE);
        if (nValue <= 0) { throw Unexpected(); }
        used = used + nValue;
    }
    if (dataOwner[SIZE - 1] != 71) { throw Unexpected(); }
    client.close();
    peerOwner.close();
"""
TIMEOUT = """    try {
        own net.TcpStream never = server.acceptAsync(DEADLINE);
        throw Unexpected();
    } catch (net.NetworkError errorValue) {
        if (errorValue.operationValue != "timeout") { throw Unexpected(); }
    }
    server.close();
"""
CANCEL = """    own Channel<int64> readyOwner = new Channel<int64>(1, 8);
    Sender<int64> signal = readyOwner.sender();
    Receiver<int64> waitValue = readyOwner.receiver();
    {
        own Task<void> childOwner = async {
            try {
BODY
                throw Unexpected();
            } finally {
                signal.trySend(-1);
                print("withdraw");
            }
        };
        int64 itemValue = 0;
        ReceiveResult<int64> delivery1 = waitValue.receive();
        if (delivery1.status == ChannelStatus.Received) { itemValue = delivery1.value; }
        if (delivery1.status != ChannelStatus.Received || itemValue != 1) { throw Unexpected(); }
    }
    yield();
"""
SIGNAL = "    signal.send(1);\n"


def source(plan: Plan):
    plan.validate()
    if plan.stage == "close-wait":
        raise ValueError("Use the C watch probe. V1 direct owners cannot escape to a sibling.")
    if plan.stage == "timeout":
        body = LISTEN + TIMEOUT
    elif plan.stage.startswith("cancel-"):
        operation = LISTEN + SIGNAL + "    own net.TcpStream idle = server.acceptAsync(DEADLINE);"
        if plan.stage == "cancel-read":
            operation = PAIR + "    own NativeBuffer dataOwner = new NativeBuffer(1);\n" + SIGNAL + \
                        "    peerOwner.readAsync(dataOwner, 0, 1, DEADLINE);"
        body = CANCEL.replace("BODY", "\n".join("            " + line for line in operation.splitlines()))
    else:
        body = PAIR + TRANSFER
    # A round is a separate invocation with its own drain and cooldown.
    return HEADER + body.replace("SIZE", str(plan.payload)).replace(
        "DEADLINE", str(plan.deadline_ms)) + '    print("done");\n}\n'
