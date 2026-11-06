import socket
import time

from v2x_bridge_15 import receive_from_ns3


def main():
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.bind(("127.0.0.1", 0))

    try:
        start = time.perf_counter()
        receive_from_ns3(sock)
        elapsed = time.perf_counter() - start

        print(f"receive_from_ns3_elapsed_s={elapsed:.6f}")

        # A função deve apenas drenar o que já estiver disponível.
        # Não deve esperar por tráfego futuro.
        if elapsed >= 0.05:
            print("FAIL receive_from_ns3 blocks waiting for future data")
            return 1

        print("PASS receive_from_ns3 is non-blocking")
        return 0

    finally:
        sock.close()


if __name__ == "__main__":
    raise SystemExit(main())
