"""Exercise the actual headless process, auth, framing, persistence and shutdown."""
import json
import os
import socket
import statistics
import subprocess
import sys
import tempfile
import time
import wave


def start(executable, directory):
    process = subprocess.Popen([executable, "--data-dir", directory, "--silent-output"],
                               stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    line = process.stdout.readline()
    if not line:
        try:
            _, diagnostic = process.communicate(timeout=5)
        except subprocess.TimeoutExpired:
            process.kill()
            _, diagnostic = process.communicate()
        raise AssertionError(f"Backend exited before ready (exit {process.returncode}): {diagnostic.strip()}")
    ready = json.loads(line)
    assert ready["event"] == "ready", ready
    return process, ready


def connect(ready):
    s = socket.create_connection((ready["host"], ready["port"]), timeout=5)
    return s, s.makefile("rb")


def rpc(s, stream, ready, method, params=None, request_id=1):
    s.sendall(json.dumps({"id": request_id, "token": ready["token"], "method": method,
                          "params": params or {}}).encode() + b"\n")
    while True:
        result = json.loads(stream.readline())
        if "event" in result:
            continue
        assert result["id"] == request_id, result
        assert "error" not in result, result
        return result["result"]


with tempfile.TemporaryDirectory(prefix="localmusic protocol ") as directory:
    executable = os.path.abspath(sys.argv[1])
    process, ready = start(executable, directory)
    try:
        s, stream = connect(ready)
        s.sendall(b'{"id":1,"method":"library.list","token":"wrong"}\n')
        assert json.loads(stream.readline())["error"]["code"] == "unauthorized"
        stream.close()
        s.close()
        s, stream = connect(ready)
        message = json.dumps({"id":2,"method":"system.info","token":ready["token"]}).encode()+b"\n"
        s.sendall(message[:10])
        s.sendall(message[10:])
        assert json.loads(stream.readline())["result"]["protocolVersion"] == 1
        s.sendall(b'{not json}\n')
        assert json.loads(stream.readline())["error"]["code"] == "parse_error"
        s.sendall(b'{"id":4,"method":"not.a.method"}\n')
        assert json.loads(stream.readline())["error"]["code"] == "unknown_method"
        rpc(s,stream,ready,"events.subscribe")
        playlist = rpc(s,stream,ready,"playlists.create",{"name":"Persistent playlist"})
        rpc(s,stream,ready,"settings.set",{"value":{"test":"saved"}})
        duplicate = subprocess.run([executable,"--data-dir",directory,"--silent-output"],capture_output=True,timeout=10)
        assert duplicate.returncode != 0 and b"Another backend" in duplicate.stderr
        samples = []
        media = os.path.join(directory, "music")
        os.mkdir(media)
        for index in range(20):
            with wave.open(os.path.join(media, f"track-{index}.wav"), "wb") as audio:
                audio.setnchannels(1)
                audio.setsampwidth(2)
                audio.setframerate(8000)
                audio.writeframes(b"\0\0" * 8000)
        scan = rpc(s,stream,ready,"library.scan",{"path":media})
        for i in range(100):
            begin = time.perf_counter()
            rpc(s,stream,ready,"player.state",request_id=i)
            samples.append((time.perf_counter()-begin)*1000)
        print(f"100 state RPCs while scanning: median {statistics.median(samples):.2f} ms, max {max(samples):.2f} ms")
        deadline = time.monotonic() + 30
        while time.monotonic() < deadline:
            status = rpc(s,stream,ready,"jobs.get",{"id":scan["id"]})
            if status["state"] in ("completed","failed"):
                break
            time.sleep(0.02)
        assert status["state"] == "completed" and status["imported"] == 20, status
        rpc(s,stream,ready,"system.shutdown")
        process.wait(timeout=10)
        assert process.returncode == 0
        stream.close()
        s.close()
        process, ready = start(executable,directory)
        s, stream = connect(ready)
        assert rpc(s,stream,ready,"settings.get")["test"] == "saved"
        assert rpc(s,stream,ready,"playlists.get",{"id":playlist["id"]})["name"] == "Persistent playlist"
        rpc(s,stream,ready,"system.shutdown")
        process.wait(timeout=10)
        assert process.returncode == 0
        stream.close()
        s.close()
        # --exit-with-stdin: when the launching process goes away (its end of the pipe closes),
        # the engine shuts down and frees the data directory instead of lingering as an orphan.
        process = subprocess.Popen([executable, "--data-dir", directory, "--silent-output", "--exit-with-stdin"],
                                   stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        assert json.loads(process.stdout.readline())["event"] == "ready"
        process.stdin.close()
        process.wait(timeout=10)
        assert process.returncode == 0, process.returncode
        process, ready = start(executable, directory)   # the lock was released
        s, stream = connect(ready)
        rpc(s,stream,ready,"system.shutdown")
        process.wait(timeout=10)
        stream.close()
        s.close()
    finally:
        if process.poll() is None:
            process.kill()
            process.wait(timeout=10)
