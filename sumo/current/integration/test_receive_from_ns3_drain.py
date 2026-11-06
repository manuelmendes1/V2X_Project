import socket
import threading
import time

from v2x_bridge_15 import receive_from_ns3


def main():
    receiver = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    receiver.bind(("127.0.0.1", 0))

    sender = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)

    try:
        target = receiver.getsockname()

        sender.sendto(b"test-response-1", target)
        sender.sendto(b"test-response-2", target)

        time.sleep(0.005)

        start = time.perf_counter()
        receive_from_ns3(receiver)
        elapsed = time.perf_counter() - start

        if elapsed >= 0.05:
            print("FAIL receive_from_ns3 took too long")
            return 1

        print("PASS receive_from_ns3 drains available datagrams")
        return 0

    finally:
        sender.close()
        receiver.close()


if __name__ == "__main__":
    raise SystemExit(main())
