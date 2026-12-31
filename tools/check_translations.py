#!/usr/bin/env python3
# Lists what the program can show that a translation (res/translations/FizzNib.<language>.xneol) hasn't got. Run it from the project's folder.
# (It misses what isn't written where it's translated, such as the names of lists' entries.)
# SPDX-License-Identifier: GPL-3.0-or-later
import glob, re, xml.etree.ElementTree as xml

STRING = r'"((?:[^"\\]|\\.)*)"'
CALLS = [r'\b(?:tr|say|lines)\(' + STRING, r'\bcommand\(\w+, ' + STRING, r'\b(?:mark|prefix|tell|error|choose|ask|show_text)\(' + STRING, r'\bask\("[^"]*", ' + STRING,
    r'\b(?:tr|say)\([^"\n]*\? ' + STRING, r'\b(?:tr|say)\([^"\n]*\? "(?:[^"\\]|\\.)*" : ' + STRING, r'\btoggle\("[^"]*", ' + STRING]

def shown():
    result = set()
    for name in glob.glob('src/gui/*.[ch]pp'):
        text = open(name, encoding='utf-8').read()
        for call in CALLS:
            for found in re.finditer(call + r'(?=\s*[,)}])', text):
                plain = re.sub(r'\\(.)', r'\1', found.group(1))
                if len(re.findall('[A-Za-z]', re.sub('%[^%]*%', '', plain))) > 1: result.add(plain)
    return result

wanted = shown()
for name in sorted(glob.glob('res/translations/*.xneol')):
    ns = '{https://neogfx.org/xneol}'
    have = {t.find(ns + 'source').text for t in xml.parse(name).getroot().iter(ns + 'text') if t.find(ns + 'target').text}
    print(name)
    for text in sorted(wanted - have): print('  not translated: ' + text)
