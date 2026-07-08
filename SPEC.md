# AltWinIME 仕様書 (v1.1)

Windows 用キーリマップ常駐ユーティリティ。単一の実行ファイル (`AltWinIME.exe`) として動作する。

v1.1 での変更点: 「Win/Alt 入れ替え」と「単押し IME 変換」を独立したオン/オフ設定にし、
設定をレジストリに永続化する。あわせてスタートアップ登録機能(トグル式)を追加する。

## 1. 目的

1. (設定 A: `SwapEnabled`) 左右の Windows キーと Alt キーを入れ替える。
2. (設定 B: `TapEnabled`) 物理 **Win キー**(`SwapEnabled` が true の場合は入れ替え後の論理 Alt キーとなるが、
   タップ判定・IME キー送出の対象は常に「物理 Win キー」で変わらない)を「単押し」した場合に、
   - 左側 → **無変換** (VK_NONCONVERT)
   - 右側 → **変換** (VK_CONVERT)
   を送出する(alt-ime-ahk と同等の IME 操作体験)。
3. 設定 A・B は独立したチェックボックス(タスクトレイの右クリックメニュー)で個別にオン/オフできる。
   組み合わせと結果は以下の通り:

   | SwapEnabled | TapEnabled | 動作 |
   |---|---|---|
   | ON | ON | 入れ替え + 単押しで IME 変換(従来動作、既定値) |
   | OFF | ON | 入れ替えなし。物理 Win キーは通常通り機能(Win+L 等は生きる)しつつ、単押しのみ無変換/変換に置き換え、スタートメニューは開かない |
   | ON | OFF | 入れ替えのみ。単押しでも常に Alt として振る舞う(IME キーは送出しない) |
   | OFF | OFF | 実質的に無効(一時停止と同じ)。UI 上は許容するが特に意味のある動作はしない |

4. 現在の実行ファイルパスをスタートアップ(レジストリ Run キー)に登録・解除するトグル機能を提供する。
5. (設定 C: `LongPressStartMenu`、既定 OFF) `SwapEnabled == true` のとき、入れ替え後の論理 Win キー
   (物理 **Alt キー**)を、他のキー・マウス操作を挟まずに 500ms 以上押し続けてから離した場合、
   スタートメニューを開く。既定では(§9 のとおり)物理 Alt 側の単押し・長押しはスタートメニューを
   開かない仕様だが、本設定を ON にすると長押し限定でこれを許可する。短い単押しの挙動は変化しない
   (依然として何も起こらない)。

## 2. 動作環境・技術方式

- 対象 OS: Windows 10 / 11 (x64)
- 言語: C++17、Win32 API のみ(外部ライブラリ・ランタイム依存なし)
- ビルド: mingw-w64 (`x86_64-w64-mingw32-g++`) による静的リンク単一 exe
- キー捕捉: 低レベルキーボードフック `SetWindowsHookEx(WH_KEYBOARD_LL)`
- タップ判定補助: 低レベルマウスフック `SetWindowsHookEx(WH_MOUSE_LL)`
- キー送出: `SendInput`
- 設定永続化: レジストリ `HKEY_CURRENT_USER\Software\AltWinIME`(§2.1)
- スタートアップ登録: レジストリ `HKEY_CURRENT_USER\Software\Microsoft\Windows\CurrentVersion\Run`(§2.2)
- 文字セット: Unicode ビルド (`-municode`、`wWinMain`)。ソースは UTF-8、コンパイル時 `-finput-charset=UTF-8`

### 2.1 設定の永続化

キー: `HKEY_CURRENT_USER\Software\AltWinIME`

| 値名 | 型 | 既定値 | 意味 |
|---|---|---|---|
| `SwapEnabled` | `REG_DWORD` | `1` | 0=OFF, 非0=ON |
| `TapEnabled` | `REG_DWORD` | `1` | 0=OFF, 非0=ON |
| `LongPressStartMenu` | `REG_DWORD` | `0` | 0=OFF, 非0=ON |

- 起動時にキーが存在しない、または値が読めない場合は既定値(両方 ON = 従来動作)を用いる。
- メニューでトグルした直後に即座に書き込む(`RegSetValueExW`, `REG_DWORD`)。書き込み失敗は無視してよい(次回起動時に既定値に戻るのみ)。

### 2.2 スタートアップ登録

キー: `HKEY_CURRENT_USER\Software\Microsoft\Windows\CurrentVersion\Run`
値名: `AltWinIME`
値: 現在の実行ファイルのフルパス(`GetModuleFileNameW` で取得し、ダブルクォートで囲む)

- 登録状態の判定(`isStartupRegistered()`): 上記値が存在し、文字列が現在の実行ファイルパス(クォート込み)と一致するかを、メニュー表示のたびに読み直して判定する(キャッシュしない)。
- 登録(`enable=true`): `RegSetValueExW` で値をセット。
- 解除(`enable=false`): `RegDeleteValueW` で値を削除(値が存在しなくてもエラー扱いしない)。
- この設定はアプリ独自レジストリキー(§2.1)とは別に、Windows 標準の Run キーを直接操作する(このほうがスタートアップフォルダのショートカット方式より確実で、README の手動手順の代替となる)。

## 3. キーコード定義

| キー | VK | スキャンコード | 拡張フラグ |
|---|---|---|---|
| 左 Win | 0x5B (VK_LWIN) | 0x5B | あり |
| 右 Win | 0x5C (VK_RWIN) | 0x5C | あり |
| 左 Alt | 0xA4 (VK_LMENU) | 0x38 | なし |
| 右 Alt | 0xA5 (VK_RMENU) | 0x38 | あり |
| 無変換 | 0x1D (VK_NONCONVERT) | 0x7B | なし |
| 変換 | 0x1C (VK_CONVERT) | 0x79 | なし |
| ダミー | 0x07 (未定義 VK) | 0x00 | なし |

## 4. リマップ仕様

### 4.1 `SwapEnabled == true` の場合(従来通り)

物理キーのイベント(down/up とも)を**ブロックし**、対応する論理キーを `SendInput` で送出する。

| 物理キー | 送出する論理キー |
|---|---|
| 左 Win | 左 Alt |
| 右 Win | 右 Alt |
| 左 Alt | 左 Win |
| 右 Alt | 右 Win |

- 送出時は上表 §3 の VK・スキャンコード・拡張フラグを `KEYBDINPUT` に設定する(`KEYEVENTF_SCANCODE` は使わず VK を主とする)。
- オートリピート(物理キー押下中の連続 down)もそのまま対応キーの down として送出する。

### 4.2 `SwapEnabled == false` の場合

- **Alt キー(左右とも)はブロックせず無加工で素通しする**(remap しない)。ただし §5.2 のタップキャンセル規則(「Win キー以外の任意のキーボードイベントで tapArmed を false にする」)は Alt キーにも引き続き適用する。
- **Win キー(左右とも)は remap しない。** 具体的な down/up 時の扱いは §5.3 に従う(単押し検出のために hook 内では状態追跡を行うが、`TapEnabled` が false、またはタップが不成立の場合はブロックせず素通しする)。

## 5. 単押し(タップ)判定仕様

対象は常に**物理 Win キー**。`SwapEnabled` の値によらず、単押し検出のトリガーは物理 Win キーで変わらない
(`SwapEnabled==true` のときは論理 Alt として送出された上でのタップ、`false` のときは無加工の Win キーとしてのタップ)。
物理 Alt キーにはタップ処理を行わない(単押しで通常どおりの Alt 動作、あるいは `SwapEnabled==true` なら入れ替え後の Win 単押しとして動作)。

### 5.1 状態変数(左右それぞれ独立に保持)

- `winDown[side]` : 物理 Win キーが押下中か
- `tapArmed[side]` : タップ成立候補か

### 5.2 判定ルール(タップの成立・不成立)

1. 物理 Win キー down(初回):`winDown=true`、`tapArmed=true` とする。
2. 同じ物理 Win キーのオートリピート down:状態変更なし。
3. **次のいずれかのイベントが発生したら、左右両方の `tapArmed` を false にする(タップ不成立)**:
   - 当該物理 Win キー以外の任意のキーボードイベント(down / up とも。他方の Win キー、Alt キーを含む。`SwapEnabled` の値によらず適用)
   - マウスのボタン down(左・右・中・X1・X2)およびホイール回転
   - 自プロセス送出イベント(§6)は除外
4. 押下時間の上限は設けない(長押し後に単独で離しても成立)。
5. `TapEnabled == false` の場合、`tapArmed` の値によらずタップは常に不成立として扱う(= IME キーは送出しない)。

### 5.3 Win キー down/up 時の実処理(`SwapEnabled` で分岐)

`tapSucceeded := tapArmed[side] && TapEnabled`(up 処理の判定に用いる)

**`SwapEnabled == true` の場合(従来通り):**

- down: 上記 §5.2 の状態更新を行い、論理 Alt の down を送出し、**イベントをブロックする**。
- up:
  - `winDown[side] == false`(フック導入前から押されていた等)ならブロックせず素通し。
  - それ以外: `tapSucceeded` なら次の順で送出(タップ成立処理、以下 `handleTapSwapped(side)`):
    1. ダミーキー down → up
    2. 論理 Alt up
    3. 無変換(左)/ 変換(右) down → up
  - `tapSucceeded == false` なら論理 Alt up のみ送出。
  - いずれの場合も**イベントをブロックする**。
  - `winDown[side]=false`, `tapArmed[side]=false` とする。

**`SwapEnabled == false` の場合(新規):**

- down: 上記 §5.2 の状態更新のみ行い、**イベントはブロックしない**(素通し。物理 Win キーはそのまま OS/他アプリに届く。これにより Win+L 等の組み合わせがリアルタイムに機能する)。
- up:
  - `winDown[side] == false` ならブロックせず素通し。
  - `tapSucceeded == true` の場合(タップ成立、以下 `handleTapUnswapped(side)`)、**イベントをブロックし**、次の順で送出する:
    1. ダミーキー down → up(物理 Win がまだ論理的に押下中である間に挿入することで、OS 側のスタートメニュー単押し判定を破棄させる)
    2. 物理 Win キーと同一の VK・スキャンコード・拡張フラグで up を `SendInput`(マーカー付き)。ブロックした本物の up の代わりに OS へ Win キー解放を伝える。
    3. 無変換(左)/ 変換(右) down → up
  - `tapSucceeded == false` の場合(他キーとの組み合わせ、または `TapEnabled==false`)、**ブロックせず素通し**(何も追加送出しない。down が既に素通しされているため、up も素通しすることで通常の Win ショートカット動作を維持する)。
  - いずれの場合も `winDown[side]=false`, `tapArmed[side]=false` とする。

### 5.4 物理 Alt キー(`SwapEnabled == true` 時の論理 Win キー)の長押しスタートメニュー(新規)

物理 Alt キーは §4.1 のとおり通常は単純な remap のみ(タップ判定なし)だが、`LongPressStartMenu == true`
の場合に限り、以下の追加処理を行う。

- 状態変数(左右独立): `altClean[side]`(down から今まで他のキーボード/マウスイベントが挟まっていないか)、
  `altPressTime[side]`(`GetTickCount64()` による押下開始時刻)。
- down(オートリピートでない初回のみ): `altPressTime[side] = GetTickCount64()`, `altClean[side] = true` とする。
  論理 Win の down は §4.1 のとおり送出する。
- 次のいずれかが発生したら該当 side の `altClean` を false にする(長押し判定を不成立にする):
  - 反対側の物理 Alt キーのイベント
  - 物理 Win キーのイベント(down/up とも)
  - Win/Alt 以外の任意のキーボードイベント
  - マウスのボタン down・ホイール回転
  - 自プロセス送出イベント・他ソフト注入イベントは除外(§6 のとおり)
- up: 通常どおり論理 Win の up を送出したうえで、
  `altClean[side] == true` かつ `LongPressStartMenu == true` かつ
  経過時間(`GetTickCount64() - altPressTime[side]`)が 500ms 以上の場合、
  続けて Ctrl+Esc(down→down→up→up の順、`VK_CONTROL`→`VK_ESCAPE`)を送出してスタートメニューを開く。
  - 理由: Windows は `SendInput` で注入された単独の Win キータップに対してはスタートメニューを
    開かない仕様(意図的な OS 側の抑制)であるため、論理 Win の up だけでは長押し後でもスタートメニューは
    開かない。Ctrl+Esc は同等の効果を持つ代替ショートカットで、注入イベントでも確実に動作する。
  - 500ms 未満の単押しでは何も追加送出しない(従来通り無反応)。

## 6. 自己送出イベントの識別

- `SendInput` 時に `KEYBDINPUT.dwExtraInfo = 0x414C574A`(マーカー)を設定する。
- フックで受けたイベントの `dwExtraInfo` がマーカーに一致する場合、**一切処理せず**(状態変更もタップキャンセルもせず)素通しする。
- 他ソフトが注入したイベント(`LLKHF_INJECTED` あり・マーカーなし)は、リマップ対象とはしないが、タップキャンセル判定(§5.2-3)には含める。

## 7. 常駐 UI(タスクトレイ)

- 起動時にタスクトレイへアイコンを登録する(アイコンはシステム標準 `IDI_APPLICATION` を使用し、リソースファイル不要とする)。
- ツールチップ: `AltWinIME (有効)` / `AltWinIME (一時停止)`(従来通り、`SwapEnabled`/`TapEnabled` の状態はツールチップに反映しなくてよい)。
- 右クリックメニュー(上から順に、`---` はセパレータ):

  ```
  有効                          [チェック: !g_paused]
  ---
  Win/Alt を入れ替える          [チェック: g_swapEnabled]
  1タップで変換/無変換          [チェック: g_tapEnabled]
  長押しでスタートメニューを許可 [チェック: g_longPressStartMenuEnabled]
  ---
  スタートアップに登録          [チェック: isStartupRegistered()]
  ---
  終了
  ```

  - `有効` — チェック付きトグル。オフ = 一時停止(フックは維持したまま全イベント素通し)。従来通り。
  - `Win/Alt を入れ替える` — `g_swapEnabled` をトグルし、レジストリ(§2.1)に保存する。
  - `1タップで変換/無変換` — `g_tapEnabled` をトグルし、レジストリ(§2.1)に保存する。
  - `長押しでスタートメニューを許可` — `g_longPressStartMenuEnabled` をトグルし、レジストリ(§2.1)に保存する(§5.4)。
  - `スタートアップに登録` — `isStartupRegistered()` の否定値で `setStartupRegistered()` を呼ぶ(§2.2)。
  - `終了`
  - 各チェック項目の状態はメニュー表示のたびに現在値から再計算する(状態をメニュー側にキャッシュしない)。

- トレイアイコンのダブルクリックで有効/一時停止をトグルする(従来通り、`g_swapEnabled`/`g_tapEnabled`/`g_longPressStartMenuEnabled` には影響しない)。
- **`g_swapEnabled`・`g_tapEnabled`・`g_longPressStartMenuEnabled` のいずれかを変更した直後**: `releaseKeys()` を呼び、保留中の論理キー押下(`winDown`/`tapArmed`/`altDown`/`altClean` の状態と、それに伴う Alt/Win の押しっぱなし)を解放してから設定を切り替える(一時停止・終了時と同様の「押しっぱなし防止」ルールを適用する)。
  - 既知の制限: 物理 Win または Alt キーを実際に押している最中に設定をトグルした場合、その 1 回に限り意図しない単発キー入力やスタートメニューの誤表示が起こり得る(すべてのキーが離された状態でのトグルを推奨、README に明記する)。
- **一時停止への遷移時および終了時**: 従来通り `releaseKeys()` を呼ぶ。

## 8. プロセス仕様

- 単一インスタンス: 名前付きミューテックス `Local\AltWinIME_Mutex` で二重起動を防止。二重起動時はメッセージボックス等を出さず静かに終了する(exit code 0)。
- ウィンドウ: メッセージ専用の不可視ウィンドウを 1 つ作成し、トレイ通知・メニューを処理する。フックはこのメッセージループのスレッドに設置する。
- フックプロシージャ内の処理は最小限とし、ブロッキング処理を行わない(Windows によるフック強制解除の回避)。
- 起動時: レジストリから `SwapEnabled`/`TapEnabled` を読み込む(§2.1)。
- 終了時: トレイアイコン削除 → 押下中キーの解放(§7)→ `UnhookWindowsHookEx` → プロセス終了。
- 権限: 通常権限で動作(manifest は asInvoker 相当)。管理者権限プロセスへのキー入力には効かない制限がある(既知の制限として README に記載)。

## 9. 既知の制限(README に明記)

- 管理者権限で動作するウィンドウ・UAC ダイアログ・セキュアデスクトップ(ロック画面等)ではリマップが効かない。全域で効かせたい場合は本 exe を管理者として実行する。
- `SwapEnabled==true` のとき、Alt 単押しによるメニューバーフォーカス(旧来の Windows 動作)は、論理 Alt では無変換/変換に置き換わるため使用できない(`TapEnabled==false` の場合を除く)。
- `SwapEnabled==true` の結果、Win+L 等のショートカットは物理 Alt 側、Alt+Tab 等は物理 Win 側で入力する。`SwapEnabled==false` ではこの入れ替えは発生しない。
- 物理 Win/Alt キーを押している最中に設定(入れ替え・タップ・長押しスタートメニュー・一時停止)をトグルすると、その場に限り想定外の単発入力が起こることがある。
- `LongPressStartMenu==true` でも、長押し中に他のキー・マウス操作を挟んだ場合はスタートメニューを開かない(§5.4 の `altClean` 判定どおり)。

## 10. 成果物

| ファイル | 内容 |
|---|---|
| `main.cpp` | 全実装(単一ファイル) |
| `app.rc` | アプリアイコンのリソーススクリプト(`IDI_APP_ICON` = 101) |
| `icon.ico` | タスクトレイ・実行ファイルアイコン(2色、シンプルな入れ替え矢印デザイン) |
| `Makefile` | mingw-w64 クロスコンパイル用 |
| `build.bat` | Windows 上で mingw-w64 (MSYS2) を使う場合のビルド |
| `README.md` | 使い方・自動起動の設定方法・既知の制限 |
| `AltWinIME.exe` | ビルド済みバイナリ |

### ビルドコマンド(正)

```
x86_64-w64-mingw32-windres app.rc -O coff -o app_res.o
x86_64-w64-mingw32-g++ -std=c++17 -O2 -municode -mwindows -static \
  -finput-charset=UTF-8 -o AltWinIME.exe main.cpp app_res.o -luser32 -lshell32 -ladvapi32
```

(レジストリ API 使用のため `-ladvapi32`、アイコンリソースのビルドに `windres` を追加。)

## 11. テスト観点(実装者向けチェックリスト)

### 従来動作(ON/ON、既定値)

- [ ] 物理 LWin 単押し → 無変換のみが IME に届く(メニューフォーカスが発生しない)
- [ ] 物理 RWin 単押し → 変換
- [ ] 物理 LWin + Tab → Alt+Tab として動作(タップ不成立)
- [ ] 物理 LAlt + L → Win+L(ロック)
- [ ] 物理 Win 押下中にマウスクリック → 離してもタップ不成立
- [ ] 物理 Win 長押し→単独で離す → タップ成立
- [ ] 一時停止中は全キーが素の動作
- [ ] 一時停止/終了時にキーが押しっぱなしにならない
- [ ] 二重起動しない

### `SwapEnabled=OFF, TapEnabled=ON`

- [ ] 物理 LWin 単押し → 無変換が IME に届き、スタートメニューは開かない
- [ ] 物理 RWin 単押し → 変換が IME に届き、スタートメニューは開かない
- [ ] 物理 Win+L → 通常通りロック画面が起動する(Win キーが入れ替わっていない)
- [ ] 物理 Win+E → 通常通りエクスプローラーが開く
- [ ] 物理 Alt 単押し → 通常の Alt 動作(メニューバーフォーカス)のまま

### `SwapEnabled=ON, TapEnabled=OFF`

- [ ] 物理 LWin 単押し → IME キーは送出されない(Alt up のみ)
- [ ] 物理 LWin 長押し→離す → 常に Alt として動作するのみ

### `SwapEnabled=OFF, TapEnabled=OFF`

- [ ] 物理キーがすべて無加工で通常動作する(一時停止と同等)

### `LongPressStartMenu`(`SwapEnabled=ON` 前提)

- [ ] OFF(既定)のとき、物理 Alt 単押し・長押しのいずれでもスタートメニューは開かない(従来通り)
- [ ] ON のとき、物理 Alt を 500ms 未満で単押し→離す → 何も起こらない(従来通り)
- [ ] ON のとき、物理 Alt を 500ms 以上単独で押し続けて離す → スタートメニューが開く
- [ ] ON のとき、長押し中に他のキー(例: Tab)やマウスクリックを挟む → スタートメニューは開かない(通常の組み合わせ動作)
- [ ] ON のとき、`SwapEnabled=OFF` に切り替えると本設定は影響しない(remap 自体が行われないため)

### 設定の永続化・スタートアップ

- [ ] メニューでチェックを変更 → 再起動後も設定が保持されている(レジストリ確認)
- [ ] `スタートアップに登録` をチェック → レジストリ Run キーに登録される
- [ ] `スタートアップに登録` のチェックを外す → レジストリ Run キーから削除される
- [ ] 設定切り替え直後にキーが押しっぱなしにならない(§7 既知の制限を除く)
