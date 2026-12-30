"""Offline desktop front end. All conversion and verification live in build.py."""
import locale
import os
from pathlib import Path
from queue import Empty, Queue
import re
import subprocess as sp
import sys
import threading
import tkinter as tk
from tkinter import filedialog, messagebox, ttk

MAC = sys.platform == "darwin"
WIN = sys.platform == "win32"
BUILDER = Path(__file__).resolve().with_name("build.py")
TITLE = "FEZ DS Builder"
STAGES = ("Проверка файлов игры", "Импорт комнат и звуков", "Подготовка деревни и поверхностей",
          "Подготовка экранов и звука", "Расчёт маршрута камеры", "Отрисовка комнат и поворотов",
          "Сборка двух образов", "Проверка и сохранение")


def russian():
    if WIN:
        import ctypes
        return ctypes.windll.kernel32.GetUserDefaultUILanguage() & 0x3ff == 0x19
    if MAC:
        try:
            languages = sp.check_output(["/usr/bin/defaults", "read", "-g", "AppleLanguages"],
                                        text=True, stderr=sp.DEVNULL, timeout=2)
            return re.search("[a-zA-Z]+", languages).group().lower() == "ru"
        except (OSError, sp.SubprocessError, AttributeError):
            pass
    return (locale.getlocale()[0] or "").lower().startswith("ru")


RU = russian()


def tr(en, ru):
    return ru if RU else en


def source(folder):
    app = folder / "FEZ.app"
    return app if app.is_dir() else folder


def discover():
    libraries = []
    games = []
    if MAC:
        games.extend([Path("/Applications/FEZ.app"), Path.home() / "Applications/FEZ.app"])
        libraries.append(Path.home() / "Library/Application Support/Steam")
    elif WIN:
        import winreg
        try:
            with winreg.OpenKey(winreg.HKEY_CURRENT_USER, r"Software\Valve\Steam") as key:
                libraries.append(Path(winreg.QueryValueEx(key, "SteamPath")[0]))
        except OSError:
            pass
        for key in ("ProgramFiles(x86)", "ProgramFiles"):
            if os.environ.get(key):
                base = Path(os.environ[key])
                libraries.append(base / "Steam")
                games.extend([base / "GOG Galaxy/Games/FEZ", base / "FEZ"])
        games.append(Path("C:/GOG Games/FEZ"))
    for library in list(libraries):
        try:
            vdf = (library / "steamapps/libraryfolders.vdf").read_text(encoding="utf-8", errors="replace")
        except OSError:
            continue
        libraries.extend(Path(p.replace("\\\\", "\\")) for p in re.findall(r'"path"\s+"([^"]+)"', vdf))
    games.extend(p / "steamapps/common/FEZ" for p in libraries)
    return next((str(source(p)) for p in games if p.is_dir()), "")


def destination(parent):
    index = 1
    dest = parent / "FEZ-DS"
    while os.path.lexists(dest) or os.path.lexists(dest.with_suffix(".build.log")):
        index += 1
        dest = parent / f"FEZ-DS-{index}"
    return dest


def reveal(path):
    try:
        if WIN:
            os.startfile(path)
        else:
            sp.Popen(["/usr/bin/open", str(path)])
    except OSError as exc:
        messagebox.showerror(TITLE, f"{path}\n{exc}")


def run(game, dest, log, events):
    python = Path(sys.executable)
    if WIN and python.name.lower() == "pythonw.exe":
        python = python.with_name("python.exe")
    try:
        with log.open("x", encoding="utf-8") as file:
            command = [python, "-u", BUILDER, game, "-o", dest]
            with sp.Popen(command, stdout=sp.PIPE, stderr=sp.STDOUT, stdin=sp.DEVNULL,
                          env=dict(os.environ, PYTHONUTF8="1", PYTHONIOENCODING="utf-8"),
                          text=True, encoding="utf-8", errors="replace",
                          creationflags=sp.CREATE_NO_WINDOW if WIN else 0) as child:
                last = ""
                for line in child.stdout:
                    file.write(line)
                    if line.strip():
                        last = line.strip()
                    match = re.match(r"^([1-8])/8\s+(.+)", line)
                    if match:
                        file.flush()
                        events.put(("step", int(match[1]), match[2]))
                if child.wait():
                    raise RuntimeError(last or tr("Build stopped.", "Сборка прервана."))
        for name in ("FEZ-DS.nds", "FEZ-DSi.nds", "SHA256SUMS"):
            if not (dest / name).is_file() or not (dest / name).stat().st_size:
                raise RuntimeError(tr("Missing output ", "Отсутствует файл ") + name)
    except (OSError, RuntimeError, ValueError) as exc:
        events.put(("error", str(exc)))
    else:
        events.put(("done", dest))


class Window:
    def __init__(self, root, testing=False):
        self.root = root
        self.busy = False
        self.events = Queue()
        self.controls = []
        root.title(TITLE)
        root.resizable(True, False)
        root.columnconfigure(0, weight=1)
        root.protocol("WM_DELETE_WINDOW", self.close)

        # A small hand-drawn isometric mark, independent of the game data.
        banner = tk.Frame(root, bg="#202039", padx=22, pady=17)
        banner.grid(sticky="ew")
        art = tk.Canvas(banner, width=52, height=56, highlightthickness=0, bg="#202039")
        art.grid(row=0, column=0, rowspan=2, padx=(0, 15))
        art.create_polygon(3, 16, 26, 3, 49, 16, 26, 29, fill="#ffe584")
        art.create_polygon(3, 16, 26, 29, 26, 54, 3, 41, fill="#f69730")
        art.create_polygon(26, 29, 49, 16, 49, 41, 26, 54, fill="#ffc039")
        family = "Helvetica" if MAC else "Segoe UI"
        tk.Label(banner, text=TITLE, fg="white", bg="#202039", font=(family, 20, "bold")).grid(
            row=0, column=1, sticky="w")
        tk.Label(banner, text="Nintendo DS  /  DS Lite  /  DSi", bg="#202039", fg="#c2c6e8",
                 font=(family, 11)).grid(row=1, column=1, sticky="w")

        body = ttk.Frame(root, padding=(22, 18))
        body.grid(sticky="ew")
        body.columnconfigure(0, weight=1)

        def field(row, label, initial):
            value = tk.StringVar(value=initial)
            def choose():
                current = Path(value.get()).expanduser()
                if current.suffix.lower() == ".app":
                    current = current.parent
                folder = filedialog.askdirectory(parent=root, title=label, mustexist=True,
                                                 initialdir=current if value.get() and current.is_dir() else Path.home())
                if folder:
                    value.set(str(source(Path(folder))) if row == 0 else folder)
            ttk.Label(body, text=label).grid(row=row, columnspan=2, sticky="w", pady=(0, 5))
            entry = ttk.Entry(body, textvariable=value, width=52)
            entry.grid(row=row+1, column=0, sticky="ew", pady=(0, 15))
            pick = ttk.Button(body, text=tr("Choose…", "Выбрать…"), command=choose)
            pick.grid(row=row+1, column=1, padx=(10, 0), pady=(0, 15))
            self.controls.extend((entry, pick))
            return value

        game_label = tr("FEZ 1.12 installation or Content folder", "Папка игры FEZ 1.12 или Content")
        if MAC:
            game_label = tr("Folder containing FEZ.app, or Content", "Папка с FEZ.app или папка Content")
        self.game = field(0, game_label, "" if testing else discover())
        home = Path.home()
        target = home / "Downloads" if (home / "Downloads").is_dir() else home
        self.folder = field(2, tr("Create a new FEZ-DS folder in", "Создать новую папку FEZ-DS в"), str(target))
        self.bar = ttk.Progressbar(body, maximum=8)
        self.bar.grid(row=4, columnspan=2, sticky="ew", pady=(6, 8))
        self.status = tk.StringVar(value=tr("Local build. Your game files stay on this computer.",
                                           "Сборка на этом компьютере. Файлы игры остаются у вас."))
        ttk.Label(body, textvariable=self.status, wraplength=500).grid(
            row=5, columnspan=2, sticky="w", pady=(0, 18))
        actions = ttk.Frame(body)
        actions.grid(row=6, columnspan=2, sticky="ew")
        self.logs = ttk.Button(actions, text=tr("Open log", "Открыть журнал"), state="disabled")
        self.logs.pack(side="left")
        self.button = ttk.Button(actions, text=tr("Build DS + DSi", "Собрать DS + DSi"),
                                 default="active", command=self.start)
        self.button.pack(side="right")
        self.controls.append(self.button)
        root.update_idletasks()
        root.minsize(root.winfo_reqwidth(), root.winfo_reqheight())

    def running(self, active):
        self.busy = active
        for control in self.controls:
            control.configure(state="disabled" if active else "normal")

    def start(self):
        if self.busy:
            return
        try:
            values = [v.get().strip().strip('"') for v in (self.game, self.folder)]
            if not all(values):
                raise ValueError(tr("Choose both folders.", "Выберите обе папки."))
            game, folder = [Path(v).expanduser().resolve() for v in values]
            if not game.is_dir() or not folder.is_dir():
                raise ValueError(tr("Check that both folders exist.", "Проверьте, что обе папки существуют."))
            game = source(game)
            dest = destination(folder)
        except (ValueError, RuntimeError, OSError) as exc:
            messagebox.showerror(TITLE, str(exc), parent=self.root)
            return
        self.running(True)
        self.bar["value"] = 0
        self.status.set(tr("Starting…", "Подготовка…"))
        self.log = dest.with_suffix(".build.log")
        self.logs.configure(state="disabled", command=lambda: reveal(self.log))
        threading.Thread(target=run, args=(game, dest, self.log, self.events)).start()
        self.root.after(100, self.poll)

    def poll(self):
        if self.log.is_file():
            self.logs.configure(state="normal")
        try:
            while True:
                kind, value, *rest = self.events.get_nowait()
                if kind == "step":
                    self.bar["value"] = value-1
                    stage = STAGES[value-1] if RU else rest[0]
                    self.status.set(f"{value}/8   {stage}")
                    continue
                self.running(False)
                if kind == "done":
                    self.bar["value"] = 8
                    self.status.set(tr("Ready in ", "Готово в папке ") + value.name)
                    reveal(value)
                else:
                    text = tr("Build stopped. Check the game folder and free space.",
                              "Сборка прервана. Проверьте папку игры и свободное место.")
                    self.status.set(text)
                    detail = f"\n\n{self.log}" if self.log.is_file() else ""
                    messagebox.showerror(TITLE, f"{text}\n\n{value[-450:]}{detail}", parent=self.root)
                return
        except Empty:
            self.root.after(100, self.poll)

    def close(self):
        if self.busy:
            messagebox.showinfo(TITLE, tr("Please wait for the build to finish.",
                                         "Дождитесь окончания сборки."), parent=self.root)
        else:
            self.root.destroy()


if __name__ == "__main__":
    test = sys.argv[1:] == ["--self-test"]
    root = tk.Tk()
    if test:
        root.withdraw()
    ui = Window(root, test)
    if test:
        ui.running(True)
        assert all(w.instate(["disabled"]) for w in ui.controls)
        ui.running(False)
        assert all(w.instate(["!disabled"]) for w in ui.controls)
        assert ui.bar["maximum"] == 8 and ui.folder.get()
        ui.close()
        print("FEZ DS window OK")
    else:
        root.mainloop()
