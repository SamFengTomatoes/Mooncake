# SPDX-License-Identifier: Apache-2.0
"""Join two trusted local commands (or one ssh -T command) with control pipes."""

import argparse
import subprocess


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--receiver", nargs="+", required=True)
    parser.add_argument("--producer", nargs=argparse.REMAINDER, required=True)
    args = parser.parse_args()
    if not args.producer:
        parser.error("missing producer command")
    with subprocess.Popen(
        args.receiver, stdin=subprocess.PIPE, stdout=subprocess.PIPE
    ) as rx:
        try:
            with subprocess.Popen(
                args.producer, stdin=rx.stdout, stdout=rx.stdin
            ) as tx:
                rx.stdout.close()
                rx.stdin.close()
                tx_rc = tx.wait()
                rx_rc = rx.wait()
        finally:
            rx.stdout.close()
            rx.stdin.close()
    return tx_rc or rx_rc


if __name__ == "__main__":
    raise SystemExit(main())
