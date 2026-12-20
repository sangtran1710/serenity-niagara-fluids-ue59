"""Capture only the saved V15 scratch system via local UE 5.9 VFXForge."""
import json
from pathlib import Path
import requests

HERE = Path(__file__).resolve().parent
SOURCE = HERE.parent / "V15/framed/color_portrait/43_niagara_deterministic_capture.request.json"
OUT = HERE / "V15_3x4"
URL = "http://127.0.0.1:19091/mcp"


def main():
    request = json.loads(SOURCE.read_text())
    args = request["arguments"]
    if request["tool_name"] != "niagara_deterministic_capture" or args["asset_path"] != "/Game/VFX/SonatFlow/Research/NS_DenseGroundCarrier_HeroCurlScratchV15":
        raise ValueError("Unexpected scratch capture request")
    if OUT.exists():
        raise FileExistsError(f"Use an empty output directory. Existing evidence at {OUT}")
    args.update(frame_count=120, output_dir=OUT.as_posix())
    with requests.Session() as session:
        def send(method, params, call_id=None):
            msg = dict(jsonrpc="2.0", method=method, params=params)
            if call_id is not None:
                msg["id"] = call_id
            response = session.post(URL, json=msg, timeout=300)
            response.raise_for_status()
            return response

        hello = send("initialize", dict(protocolVersion="2025-11-25", capabilities={},
                     clientInfo=dict(name="Stage1Preview", version="1")), 1)
        session.headers["Mcp-Session-Id"] = hello.headers["Mcp-Session-Id"]
        send("notifications/initialized", {})
        result = send("tools/call", dict(name="call_tool", arguments=request), 2).json()["result"]
        data = result["structuredContent"]
        if result.get("isError") or not data.get("success"):
            raise RuntimeError(str(data)[:600])
    manifest = json.loads((OUT / "CaptureManifest.json").read_text())
    frames = manifest["frames"]
    print(manifest["asset_path"], len(frames), len({f["sha256"] for f in frames}), frames[0]["sha256"])


if __name__ == "__main__":
    main()
