import socket
import struct
import threading
import unittest

from dns_latency import classify, measure, percentile, query


def response(packet, flags=0x8180):
    return packet[:2] + struct.pack("!H", flags) + packet[4:]


class LatencyTest(unittest.TestCase):
    def test_reply_validation(self):
        packet = query("localhost", 42)
        self.assertEqual(classify(packet, response(packet), 0), "ok")
        self.assertEqual(
            classify(packet, response(packet, 0x8183), 0), "unexpected_rcode"
        )
        self.assertEqual(classify(packet, response(packet, 0x8183), 3), "ok")
        self.assertEqual(classify(packet, response(packet, 0x8380), 0), "invalid")
        self.assertEqual(classify(packet, packet, 0), "invalid")
        self.assertEqual(
            classify(packet, response(query("localhost", 43)), 0), "invalid"
        )
        self.assertEqual(
            classify(packet, response(query("otherhost", 42)), 0), "invalid"
        )
        self.assertEqual(classify(packet, b"", 0), "invalid")

    def test_percentiles(self):
        self.assertIsNone(percentile([], 95))
        self.assertEqual(percentile(list(range(1, 101)), 95), 95)
        self.assertEqual(percentile([3, 1, 2], 100), 3)

    def test_query_validation(self):
        for name in ("", "a..b", "a" * 64, ".".join(["a" * 63] * 4)):
            with self.assertRaises(ValueError):
                query(name, 0)

    def test_measure_reports_success_and_timeout(self):
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as server:
            server.bind(("127.0.0.1", 0))
            server.settimeout(2)

            def serve():
                packet, addr = server.recvfrom(1024)
                server.sendto(response(packet), addr)
                server.recvfrom(1024)  # deliberately ignore the second request

            thread = threading.Thread(target=serve)
            thread.start()
            report = measure(
                "127.0.0.1", server.getsockname()[1], "localhost", 2, 0, 0.1, 0
            )
            thread.join()
        self.assertEqual(report["outcomes"]["ok"], 1)
        self.assertEqual(report["outcomes"]["timeout"], 1)
        self.assertEqual(report["success_pct"], 50)
        self.assertIsNotNone(report["successful_latency_ms"]["p99"])


if __name__ == "__main__":
    unittest.main()
