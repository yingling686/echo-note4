from engine import *
import tempfile
def check():
    with tempfile.TemporaryDirectory() as t:
        e=Engine(Path(t))
        for r in e.cfg["habits"]:r["enabled"]=True
        e.apply()
        e.request()
        for _ in range(1200):
            e.poll()
            if not e.busy:break
            time.sleep(.1)
        assert not e.busy,e.status
        s=e.screen
        print(e.status,len(s.images),len(s.cards),len(s.list_pages),len(s.marked),len(s.custom))
        assert '已同步' in e.status
        for _ in range(10):
            s.advance()
            assert s.render().size==(400,300)
if __name__=="__main__":check()
