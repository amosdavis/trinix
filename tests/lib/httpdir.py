"""tests/lib/httpdir.py DIR [PORT] - serve DIR over HTTP on the host's
127.0.0.1 (the guest reaches it as 10.0.2.2), quietly: the mock
mirror.trinixos.com of docs/PKG.md for tests/pkg and ./trinix.sh. With
no PORT (or 0) a free one is taken; the port is printed on the first
line either way."""
import functools
import http.server
import sys


class Quiet(http.server.SimpleHTTPRequestHandler):
    def log_message(self, *args):
        pass


def main():
    handler = functools.partial(Quiet, directory=sys.argv[1])
    port = int(sys.argv[2]) if len(sys.argv) > 2 else 0
    srv = http.server.ThreadingHTTPServer(("127.0.0.1", port), handler)
    print(srv.server_address[1], flush=True)
    srv.serve_forever()


main()
