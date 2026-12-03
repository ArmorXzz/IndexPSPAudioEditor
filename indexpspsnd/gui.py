# -*- coding: utf-8 -*-
"""Minimal tkinter GUI: browse sections/samples, export and replace."""

import os
import tkinter as tk
from tkinter import filedialog, messagebox, ttk

from .pspsnd import Pspsnd
from .report import validate


class App(tk.Tk):
    def __init__(self, path=None):
        tk.Tk.__init__(self)
        self.title("IndexPSPSNDEditor")
        self.geometry("900x560")
        self.ps = None
        self._cur = None
        top = tk.Frame(self); top.pack(fill="x", padx=6, pady=4)
        tk.Button(top, text="打开 PSPSND…", command=self.open_file).pack(side="left")
        tk.Button(top, text="导出 WAV…", command=self.export_wav).pack(side="left", padx=4)
        tk.Button(top, text="替换 WAV…", command=self.replace_wav).pack(side="left")
        tk.Button(top, text="另存为…", command=self.save_as).pack(side="left", padx=4)
        self.lbl = tk.Label(top, text="未加载"); self.lbl.pack(side="left", padx=8)
        body = tk.Frame(self); body.pack(fill="both", expand=True, padx=6, pady=4)
        self.tv = ttk.Treeview(body, columns=("size", "rate"), show="tree headings")
        self.tv.heading("#0", text="段 / 样本"); self.tv.heading("size", text="字节")
        self.tv.heading("rate", text="采样率")
        self.tv.column("#0", width=420); self.tv.column("size", width=90, anchor="e")
        self.tv.column("rate", width=90, anchor="e")
        self.tv.pack(side="left", fill="both", expand=True)
        sb = tk.Scrollbar(body, command=self.tv.yview); sb.pack(side="left", fill="y")
        self.tv.configure(yscrollcommand=sb.set)
        self.tv.bind("<<TreeviewSelect>>", self.on_select)
        if path:
            self.load(path)

    def open_file(self):
        p = filedialog.askopenfilename(filetypes=[("PSPSND", "*.BIN *.bin"), ("All", "*.*")])
        if p:
            self.load(p)

    def load(self, path):
        self.ps = Pspsnd(path)
        self.tv.delete(*self.tv.get_children())
        for sec in self.ps.sections:
            node = self.tv.insert("", "end", text="段 %d" % sec.index,
                                  values=("", ""), open=False)
            for sp in sec.samples:
                self.tv.insert(node, "end", iid="%d:%d" % (sec.index, sp.index),
                               text="  #%d" % sp.index, values=(sp.size, sp.rate))
        r = validate(self.ps)
        self.lbl.config(text="%s  段 %d  样本 %d  问题 %d" %
                             (os.path.basename(path), r.sections, r.samples, len(r.problems)))

    def on_select(self, _evt=None):
        sel = self.tv.selection()
        self._cur = None
        if sel and ":" in sel[0]:
            seg, idx = sel[0].split(":")
            self._cur = (int(seg), int(idx))

    def export_wav(self):
        if not (self.ps and self._cur):
            return messagebox.showinfo("提示", "先选一个样本")
        out = filedialog.asksaveasfilename(defaultextension=".wav",
                                           filetypes=[("WAV", "*.wav")])
        if not out:
            return
        self.ps.extract_wav(self._cur[0], self._cur[1], out)
        self.lbl.config(text="已导出 %s" % os.path.basename(out))

    def replace_wav(self):
        if not (self.ps and self._cur):
            return messagebox.showinfo("提示", "先选一个样本")
        src = filedialog.askopenfilename(filetypes=[("WAV", "*.wav")])
        if not src:
            return
        try:
            self.ps.replace_wav(self._cur[0], self._cur[1], src)
        except Exception as exc:
            return messagebox.showerror("替换失败", str(exc))
        messagebox.showinfo("完成", "已替换（等长），记得另存为")

    def save_as(self):
        if not self.ps:
            return
        out = filedialog.asksaveasfilename(defaultextension=".BIN",
                                           filetypes=[("PSPSND", "*.BIN")])
        if out:
            self.ps.save(out)
            self.lbl.config(text="已保存 %s" % os.path.basename(out))


def main():
    App().mainloop()


if __name__ == "__main__":
    main()
