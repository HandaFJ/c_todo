# Todo Memory Lab

<img width="1144" height="968" alt="app" src="https://github.com/user-attachments/assets/07f35be8-1589-4059-b8d9-3d766e3d3d18" />

C と GTK4 で作った ToDo アプリです。動的配列（`malloc` / `realloc` / `free`）による
メモリ管理の挙動を観察・学習することを目的としています。

## 機能

- ToDo の追加（Enter キーまたは「追加」ボタン）
- ToDo の編集（「編集」→ 入力 →「確定」/ Enter）
- ToDo の削除
- 容量を倍々に増やす動的配列（初期容量 2）

## 必要環境

- C コンパイラ（C11 対応）
- CMake 3.16 以上
- pkg-config
- GTK 4 開発ライブラリ

### インストール例

```sh
# macOS (Homebrew)
brew install gtk4 pkg-config cmake

# Ubuntu / Debian
sudo apt install build-essential cmake pkg-config libgtk-4-dev
```

## ビルドと実行

```sh
cmake -S . -B build
cmake --build build
./build/todo_gtk4
```

## ディレクトリ構成

```
.
├── CMakeLists.txt
├── README.md
├── .gitignore
└── src/
    └── main.c
```

## コードの構成（src/main.c）

| 区分                                                         | 内容                                                         |
| ------------------------------------------------------------ | ------------------------------------------------------------ |
| `Todo` / `TodoList`                                          | ID とヒープ上のタイトル文字列、動的配列                      |
| `mem_trace_*`                                                | メモリ観察用フック（初期状態は空。ログ出力などを追加できる） |
| `add_todo` / `edit_todo_title` / `remove_todo` / `free_list` | メモリ管理ロジック                                           |
| `rebuild_listbox` ほか                                       | GTK4 の UI ロジック                                          |

## 備考

`mem_trace_*` 関数に `g_print` や `printf("%p")` を入れると、
`realloc` による配列の移動、編集時の文字列バッファの入れ替え、
削除時の `free` のタイミングなどを確認できます。

```sh
# Linux: メモリエラーの検査
valgrind --leak-check=full ./build/todo_gtk4
```
