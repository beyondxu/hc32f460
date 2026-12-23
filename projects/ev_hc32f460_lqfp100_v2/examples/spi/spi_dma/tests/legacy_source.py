"""Select PA0 code before comparing against the frozen continuous CE template."""
import re

def legacy_source(path):
    text = path.read_bytes().decode('latin1')
    def choose(m):
        yes, _, no = m[2].partition('#else\n')
        return yes if m[1] else no
    return re.sub(r'^#if (!?)TPH_D1_PB8\n(.*?)^#endif /\* board \*/\n',choose,text,flags=re.M|re.S)
