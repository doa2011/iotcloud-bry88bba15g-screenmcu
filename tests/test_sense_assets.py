import hashlib
import importlib.util
from pathlib import Path
import unittest
from PIL import Image

p=Path(__file__).resolve().parents[1]/"tools"/"prepare_sense_assets.py"
spec=importlib.util.spec_from_file_location("prepare",p)
m=importlib.util.module_from_spec(spec)
spec.loader.exec_module(m)

class Assets(unittest.TestCase):
    def test_alpha_and_endianness(self):
        im=Image.new("RGBA",(2,1))
        im.putdata([(255,0,0,127),(0,255,0,0)])
        self.assertEqual(m.convert(im,160),((2,1),b"\x00\xf8\x7f\xe0\x07\x00"))
    def test_resize(self):
        size,pixels=m.convert(Image.new("RGBA",(320,160)),160)
        self.assertEqual(size,(160,80))
        self.assertEqual(len(pixels),160*80*3)
    def test_pack(self):
        import struct, zlib
        data = b"\x00\xf8\xff"
        pack = m.build_pack([(17,1,1,data)])
        self.assertEqual(struct.unpack_from("<8sIHH", pack), (b"IOTSNS01",39,1,0))
        self.assertEqual(struct.unpack_from("<HHHHIII",pack,16),(17,1,1,0,36,3,zlib.crc32(data)))
        self.assertEqual(pack[36:],data)
        with self.assertRaises(ValueError):
            m.build_pack([(17,1,1,b"" )])
    def test_rle(self):
        import struct, zlib
        pixel=b"\x01\x02\xff"
        raw=pixel*300
        self.assertEqual(m.rle_pixels(raw), bytes([255])+pixel+bytes([45])+pixel)
        p=m.build_pack([(17,300,1,raw)],True)
        self.assertEqual(struct.unpack_from("<HHHHIII",p,16),(17,300,1,1,36,8,zlib.crc32(raw)))
        self.assertEqual(p[36:],m.rle_pixels(raw))
        p=m.build_pack([(17,1,1,pixel)],True)
        self.assertEqual(struct.unpack_from("<H",p,22),(0,))
    def test_hd_budget_and_priority(self):
        # High entropy pixels force a real byte budget, unlike solid fixtures.
        import random
        rng = random.Random(4)
        im = Image.frombytes("RGBA",(256,128),rng.randbytes(256*128*4))
        sources = [(15,"Weather/cloud_1.png",im),
                   (53,"Weather/rain_fall.png",im),
                   (77,"Weather/weather_1.png",im),
                   (1,"FlipAnim/Background/flip_bg.png",im)]
        entries = m.hd_entries(sources,budget=65000)
        self.assertLessEqual(len(m.build_pack(entries,True)),65000)
        result = {i:(w,h) for i,w,h,_ in entries}
        self.assertGreater(result[15][0],20)
        self.assertGreater(result[77][0],64)
        self.assertEqual(result[1],(20,10))
        self.assertEqual(entries,m.hd_entries(sources,budget=65000))
        with self.assertRaises(ValueError):
            m.hd_entries(sources,budget=10)
    def test_hd_transparent_pixels(self):
        self.assertEqual(m.hd_pixels(Image.new("RGBA",(1,1),(255,1,2,0)),20),
                         ((1,1),b"\x00\x00\x00"))
    def test_source_pin(self):
        data=b"abc"
        entry={"bytes":3,"git_blob":hashlib.sha1(b"blob 3\0abc").hexdigest(),"path":"test"}
        m.verify_blob(data,entry)
        with self.assertRaises(ValueError):
            m.verify_blob(b"abd",entry)

if __name__=="__main__":
    unittest.main()
