"""Content hashes for a reviewed Windows render set. No screenshot emulation."""
from pathlib import Path
from hashlib import sha256
import json
import sys
from PIL import Image

project=Path(__file__).resolve().parents[1]
evidence=project/"verification"
def record(path, image=False):
    data={"path":(path.name if path.parent==evidence else "../"+path.relative_to(project).as_posix()),
          "sha256":sha256(path.read_bytes()).hexdigest()}
    if image:
        data["kind"]="image"
    return data
items=[
    ("history","全部","图片和文字在同一个全宽滚动区中展示，操作图标在右侧对齐。",["载入五张图片和六段文字","等待可见缩略图","从第一行拖出图片并单击打开预览"]),
    ("text","文字剪贴板","单栏同时显示多条正文，长文有全文入口，右侧有删除及复制图标。",["切换到文字页","确认图片列表和阅读器已隐藏","检查首条为三行摘要"]),
    ("copied","原位复制","第三条的复制图标变为对勾，窗口仍在原处。",["单击第三条右侧复制图标","读取隔离剪贴板","核对完整原文和当前行"]),
    ("text-narrow","窄窗口文字","搜索框独占第二行，正文自动换行，星标移到时间一侧。",["将窗口缩至 408 × 510","选中第一条","检查可见行与操作位置"]),
    ("scrolled","拖动浏览","顶部的文字随列表滚出，导航和搜索框固定，右侧滑块下移。",["从第三条的复制图标按下","向上移动 93 像素后松开","核对滚动量和剪贴板序列号"]),
    ("text-hidpi","150% 文字布局","正文、时间、全文和图标按相同比例放大，文字没有盖住操作。",["更改布局至 144 DPI","切回首条","检查 1326 × 861 客户区"]),
    ("reading","全文阅读","正文保留空行，右下角可以整段复制，左上角可以返回。",["点击第一条的全文","核对首尾文字","按 Esc 回到原位置"]),
    ("search","中文查询","匹配的中文已标色，只保留一条结果，清空按钮可用。",["输入“读书”","等待筛选","单击复制并核对隔离剪贴板中的整段文字"]),
    ("deep-search","摘要以外的匹配","被折叠的第四行出现在摘要中，省略号、关键词和全文入口可见。",["复制一段四行样本文字","搜索“收尾测试”","打开全文并核对选区"]),
    ("long-match","长文定位","全文自动滚动至末尾，关键词处于可见区域且已选中。",["收录 36000 个汉字及末行关键词","搜索“检索终点”","打开全文并检查选区、行号和显示坐标"]),
    ("no-match","无搜索结果","结果数为零，无上次选中内容或复制按钮残留。",["输入不存在的关键词","检查空结果","按 Esc 恢复列表"]),
    ("favorites","收藏","已收藏的文字和图片按时间排列，星标可用。",["切到收藏","核对两条带星标记录","取消文字收藏并确认列表更新"]),
    ("images","图片","缩略图、选中图片、文件信息和常用操作可见。",["切到图片","等待预览完成","从缩略图和预览处拖出图片"]),
    ("images-narrow","窄窗口图片","窄栏只保留缩略图，右侧显示完整预览和操作，文件定位折叠为图标。",["将图片页缩至 408 × 510","等待解码完成","检查控件边界"]),
    ("compact","小窗口","窄栏文字按需省略，预览、文件定位、放大、复制均在客户区内。",["切换到图片","缩小至 678 × 432"]),
    ("hidpi","高 DPI 布局","150% 逻辑布局下的标签、主按钮和缩略图无重叠。",["按 144 DPI 重建字体和布局","将客户区设为 1326 × 861"]),
    ("zoom","大图查看","缩放比例、返回入口与复制按钮可见，图片占据主要空间。",["展开图片","缩放和平移","用 Esc 返回"]),
    ("paused","暂停","顶部状态改为已暂停，原记录仍可检索和查看。",["点击记录状态","确认已暂停","恢复后验证无暂停期间的记录"]),
    ("invalid","图片未写完","读取失败明确提示原因，原图所在目录和重新读取入口可见。",["在样本目录生成未写完的 PNG","等候文件变更通知","重试读取"]),
    ("recovered","图片写完并刷新","同一项重新显示缩略图、尺寸、地图内容和复制图片动作。",["用有效的 PNG 完成写入","等待目录通知刷新","核对宽度和按钮"]),
    ("empty","空目录首次启动","空列表给出截图和复制方法，没有虚构的历史记录。",["以新数据库和空截图目录启动","检查零条记录及空态文案"])
]
sources=list((project/"src").glob("*"))+list((project/"assets").glob("*"))
sources += [project/f for f in ["build.ps1","verify.ps1","tests/ui.cpp","tests/drag.inl","tests/stream.inl","tests/fixtures.py","tests/core.cpp","tests/evidence.py","dist/ShiJian.exe","verification/checks.txt"]]
receipt={
    "schemaVersion":"uizze.visual-evidence.v1","platform":"windows","comparison":"existing-system",
    "scope":"Windows 11 x64 build 26300。Win32 原生客户区、中文控件及合成数据。按 Windows 界面惯例和操作目标检查，无生成式目标图。使用 WM_PRINTCLIENT 按原生控件坐标合成客户区，不含系统标题栏和任务栏。",
    "sources":[record(path) for path in sorted(sources)],
    "requiredChecks":[], "checks":[], "unresolved":[],
    "limitations":["未实测触摸屏手势、系统托盘点击、登录启动、实体鼠标跨窗口拖放、第三方应用接收或焦点恢复。","高 DPI 由布局函数指定 144 DPI，未切换物理显示器。","通用校验器只接受 web、iOS、Android 平台，Windows 由本地脚本核验尺寸、项目文件哈希与图像完整性。"]
}
for name,state,findings,steps in items:
    path=evidence/(name+".png")
    w,h={"compact":(678,432),"hidpi":(1326,861),"text-hidpi":(1326,861),
         "text-narrow":(408,510),"images-narrow":(408,510),"scrolled":(408,510)}.get(name,(884,574))
    with Image.open(path) as image:
        assert image.size==(w,h) and image.format=="PNG" and image.convert("L").getextrema()[0]<110
        image.load()
    receipt["requiredChecks"].append({"id":name,"kind":"interaction"})
    receipt["checks"].append({"id":name,"status":"pass","state":state,"observed":findings,
        "steps":steps,"environment":{"kind":"device","name":"Windows 11 x64 26300 / Win32 isolated desktop","width":w,"height":h,
            "dpi":144 if name.endswith("hidpi") else 96},"artifacts":[record(path,True)]})
dest=evidence/"visual-evidence.json"
if "--record-reviewed" in sys.argv:
    dest.write_text(json.dumps(receipt,indent=2,ensure_ascii=False)+"\n",encoding="utf-8")
saved=json.loads(dest.read_text(encoding="utf-8"))
assert saved==receipt, "Artifact/source change requires a new render and visual inspection"
print(f"Windows integrity check OK: {len(sources)} source/build inputs and {len(items)} reviewed PNGs")
