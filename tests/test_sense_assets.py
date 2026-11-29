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
    def test_source_pin(self):
        data=b"abc"
        entry={"bytes":3,"git_blob":hashlib.sha1(b"blob 3\0abc").hexdigest(),"path":"test"}
        m.verify_blob(data,entry)
        with self.assertRaises(ValueError):
            m.verify_blob(b"abd",entry)

if __name__=="__main__":
    unittest.main()
