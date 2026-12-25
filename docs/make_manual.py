#!/usr/bin/env python3
"""docs/manual.html 의 {{그림이름}} 자리에 docs/screenshots 의 그림을 넣어 dist/사용 설명서.html 을 만든다."""
import base64, os, re
os.chdir(os.path.dirname(os.path.abspath(__file__)))
alt = {'m_list': '중복을 찾은 화면', 'm_photo': '사진을 나란히 비교하는 화면', 'm_diff': '두 글의 다른 부분을 보여 주는 화면', 'm_opt': '옵션을 펼친 화면', 'm_name': '소설 이름 정리의 바뀔 이름 화면', 'm_novel': '소설 이름 형식 맞추기 화면', 'm_split': '작가와 작품 폴더로 나누어 넣는 창', 'm_tail': '회차와 꼬리글 맞추기 화면', 'm_name2': '글자 바꾸기와 번호 붙이기를 함께 쓴 화면'}
def img(m):
    b = base64.b64encode(open(f'screenshots/{m[1]}.png', 'rb').read()).decode()
    return f'<img alt="{alt[m[1]]}" src="data:image/png;base64,{b}">'
s = re.sub(r'\{\{(\w+)\}\}', img, open('manual.html', encoding='utf-8').read())
open('../dist/사용 설명서.html', 'w', encoding='utf-8').write(s)
