import ctypes, sys
from concurrent.futures import ThreadPoolExecutor
from ctypes import c_void_p, c_char_p, c_size_t, c_uint, POINTER, byref, Structure
d3dc = ctypes.WinDLL('d3dcompiler_47.dll')
class MACRO(Structure): _fields_ = [('Name', c_char_p), ('Definition', c_char_p)]
class Blob(Structure): pass
d3dc.D3DCompile.argtypes = [c_void_p, c_size_t, c_char_p, POINTER(MACRO), c_void_p, c_char_p, c_char_p, c_uint, c_uint, POINTER(c_void_p), POINTER(c_void_p)]
def blob_text(p):
    if not p: return ''
    vt = ctypes.cast(p, POINTER(POINTER(c_void_p))).contents
    getptr = ctypes.WINFUNCTYPE(c_void_p, c_void_p)(vt[3]); getsz = ctypes.WINFUNCTYPE(c_size_t, c_void_p)(vt[4])
    return ctypes.string_at(getptr(p), getsz(p)).decode('utf-8', 'replace')
src = open(sys.argv[1], 'rb').read()
base = dict(SAMPLE_COUNT='128', RADIUS_SCALE='4.09', MAX_RADIUS='79', HL_GAIN='8', HL_THRESHOLD='0.2', BLADES='0', BLADE_ROT='0', FILL='1', EDGE_FIX='1', PREP_SPLIT='1', DEBUG_VIEW='0')
LOOK = {'CAT_EYE':'0.8','ANAMORPHIC':'1','DISC_EDGE':'(-0.5)','FRINGE':'0.5','FOCUS_VIEW':'1'}
ok = True
for entry, prof, extra in [('main_gather','cs_5_1',dict(LOOK,FIELD='1')),('main_gather','cs_5_1',dict(LOOK,FIELD='0')),('main_prep','cs_5_1',dict(LOOK,FIELD='0')),('main_composite','ps_5_1',dict(LOOK,FIELD='0')),('main_gather','cs_5_1',dict(LOOK,FIELD='1',CELLS='1',LENS_COC='1',BLADES='6',LOOK_EDGE='(0.5)')),('main_gather','cs_5_1',{'FIELD':'0','CELLS':'1','LENS_COC':'1'}),('main_prep','cs_5_1',{'FIELD':'0','CELLS':'1','LENS_COC':'1'}),('main_gather', 'cs_5_1', {'FIELD': '1'}), ('main_gather', 'cs_5_1', {'FIELD': '0'}), ('main_fill', 'cs_5_1', {'FIELD': '1'}), ('main_fill', 'cs_5_1', {'FIELD': '0'}),
                           ('main_prep', 'cs_5_1', {'FIELD': '0'}), ('main_composite', 'ps_5_1', {'FIELD': '0'}), ('main_composite_vs', 'vs_5_1', {'FIELD': '0'}), *[('main_composite', 'ps_5_1', {'FIELD': '0', 'LENS_COC': '1', 'CELLS': '1', 'PART': str(i)}) for i in (1, 2, 3, 4)],
                           ('main_gather', 'cs_5_1', {'FIELD': '1', 'LENS_COC': '1', 'CELLS': '1', 'LIGHT': '1'}), ('main_gather', 'cs_5_1', {'FIELD': '0', 'LENS_COC': '1', 'CELLS': '1', 'LIGHT': '1'}), ('main_fill', 'cs_5_1', {'FIELD': '1', 'LENS_COC': '1', 'CELLS': '1', 'LIGHT': '1'}),
                           ('main_composite', 'ps_5_1', {'FIELD': '0', 'EDGE_FIX': '0'}), ('main_prep', 'cs_5_1', {'FIELD': '0', 'EDGE_FIX': '0', 'PREP_SPLIT': '0'}), ('main_prep', 'cs_5_1', {'FIELD': '0', 'HISTORY': '1'}), ('main_fill', 'cs_5_1', {'FIELD': '1', 'HISTORY': '1'})]:
    m = dict(base); m.update(extra)
    arr = (MACRO * (len(m) + 1))(*[MACRO(k.encode(), v.encode()) for k, v in m.items()], MACRO(None, None))
    code, errs = c_void_p(), c_void_p()
    hr = d3dc.D3DCompile(src, len(src), b'PhotoBokeh.hlsl', arr, None, entry.encode(), prof.encode(), 1 << 15, 0, byref(code), byref(errs))
    msg = blob_text(errs.value)
    print(f"{entry:20s} {prof} {extra}: {'OK' if hr == 0 else 'FAIL %08x' % (hr & 0xffffffff)} {msg.strip()[:400]}")
    ok &= hr == 0
def bytecode(entry, prof, extra, count):
    m = dict(base, SAMPLE_COUNT=count); m.update(extra)
    arr = (MACRO * (len(m) + 1))(*[MACRO(k.encode(), v.encode()) for k, v in m.items()], MACRO(None, None))
    code, errs = c_void_p(), c_void_p(); hr = d3dc.D3DCompile(src, len(src), b'PhotoBokeh.hlsl', arr, None, entry.encode(), prof.encode(), 1 << 15, 0, byref(code), byref(errs))
    return blob_text(code.value) if hr == 0 else None
PHOTO = {'LENS_COC': '1', 'CELLS': '1', 'LIGHT': '1'}
fixed = [('main_prep', 'cs_5_1', {'FIELD': '0', **x}) for x in ({}, {'HISTORY': '1'}, PHOTO)] + [('main_composite', 'ps_5_1', {'FIELD': '0', **x}) for x in ({}, PHOTO, *[{**PHOTO, 'PART': str(i)} for i in (1, 2, 3, 4)])]
with ThreadPoolExecutor(4) as pool: codes = list(pool.map(lambda j: bytecode(*j[0], j[1]), [(f, c) for f in fixed for c in ('128', '96', '48')]))
for i, f in enumerate(fixed):
    same = codes[3 * i] is not None and len(set(codes[3 * i:3 * i + 3])) == 1; ok &= same
    print(f"{f[0]:20s} {f[2]}: {'OK   the same code at every quality' if same else 'FAIL quality changes this code: the plugin must not reuse it'}")
cpp = open('src/PhotoBokeh.cpp', encoding='utf-8').read(); once = 'kind == GATHER || kind == FILL ? st.quality : 128' in cpp; ok &= once
print(f"{'OK  ' if once else 'FAIL'} a new quality compiles only the shaders that use it")
sys.exit(0 if ok else 1)
