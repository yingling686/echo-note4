import base64
import json
import os
import subprocess
import sys
import threading

def start():
    proc=subprocess.Popen([os.environ["NOTE4_BRIDGE"]],stdin=subprocess.PIPE,stdout=subprocess.PIPE)
    def write():
        for seq,line in enumerate(sys.stdin,1):
            name=line.strip()
            if not name: break
            with open(name,"rb") as f:
                msg={"id":seq,"command":"show","format":"gray16","png":base64.b64encode(f.read()).decode()}
            proc.stdin.write(json.dumps(msg).encode()+b"\n")
            proc.stdin.flush()
        proc.stdin.close()
    threading.Thread(target=write,daemon=True).start()
    for line in proc.stdout:
        resp=json.loads(line)
        event=resp.get("event")
        if event=="connected": print("ready",flush=True)
        if event=="key" and resp["action"]=="Short": print(resp["key"],flush=True)
        if event=="key" and resp["action"]=="Long" and resp["key"] in ("Up","Down"):
            print("Long"+resp["key"],flush=True)
        if event=="disconnected":
            if resp.get("reason")=="DeviceExit": print("paused",flush=True)
            else: print("NOTE4 连接中断",str(resp.get("reason",""))[:60],file=sys.stderr)
            break
        if "ok" in resp:
            if not resp["ok"]:
                print("NOTE4 显示失败",file=sys.stderr)
                proc.stdin.close()
                break
            print("shown",flush=True)
    try:proc.wait(5)
    except subprocess.TimeoutExpired:proc.terminate()

if __name__=="__main__": start()
