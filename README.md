# CATAPULT

ワンノブ・ビルドアップ用エフェクト。Intensity ノブを上げていくと音が細く遠くなって緊張感が溜まり、0% に一気に戻すとドロップになる。投石機（カタパルト）を引いて溜めて放つイメージで、7つのプリセットは Soft から Extreme まで段階的に効きが強くなる。

中身は公開情報（レビュー記事とプリセット分解）から再構成した自前の DSP で、他社製品のコードやアセットは使っていない。プラグイン名とプリセット名も独自のもの。チェーンは次の順で組んである。

1. 24dB/oct のハイパススイープ（TPT SVF を2段。前半から効くカーブで、40% でも低音がはっきり細る）
2. プレゼンス持ち上げ（3.2kHz）とエアシェルフ（7kHz〜）の EQ ムーブ
3. 2倍オーバーサンプリングの tanh サチュレーション
4. バーバーポール・フェイザー（120Hz→6kHz を指数スイープする全域通過フィルタ2系統をクロスフェード）
5. バーバーポール・周波数シフター（音そのものを際限なく上昇させる。リバーブ／ディレイへのセンド前段にあるので、残響も一緒に上がっていく）
6. リバーブへのセンド（Freeverb 方式、8コム+4オールパス）
7. テンポ同期のピンポンディレイ（付点8分、ホストのテンポに追従）
8. ノイズライザー（入力エンベロープ＋LFO でフィルタと音量を変調）
9. シェパードトーン（9 partial、対数周波数で循環）
10. M/S ワイドニング
11. リンクド・バスコンプレッサとソフトシーリング

Intensity 0% ではビット単位で無加工（ドライと完全一致）。100% を超えると出力が絞られ、Hard / Extreme では 110% で完全な無音になる（Medium もほぼ無音）。本家と同じ挙動。

## プリセット

| # | 名前 | 段階 | ハイパス上限 | 備考 |
|---|------|------|--------------|------|
| 1 | Warm Up | Soft | 220Hz | リバーブのみ |
| 2 | Echo Drift | Soft | 220Hz | ディレイ追加 |
| 3 | Halfway Up | Medium | 9kHz | ハイパス全開 |
| 4 | Spiral | Medium | 9kHz | ディレイ追加（初期値） |
| 5 | Tightrope | Hard | 14kHz | ノイズ+シェパード追加 |
| 6 | Freefall | Hard | 14kHz | ディレイも全部入り |
| 7 | Breaking Point | Extreme | 16kHz | 全部最大、110%で完全ダック |

プリセット名は緊張感の段階を表す独自の命名（Warm Up → Breaking Point）。

## 使い方

- Intensity: 0〜110%。オートメーションでビルドアップ区間に合わせて上げるのが基本。ドラッグは上下、Shift で微調整、ダブルクリックで 0 に戻る。右のテンションメーターが同じ値をバーでも表示する。
- GUI は 560×560 の正方形、ミニマルな構成。細いリングのノブ中央に数値表示、右に細いテンションバー、下にプリセット切り替えとマクロコントロール。フォントは Inter（Light / Medium）を埋め込み。
- Preset: 前後ボタンかドットで切り替え。
- Bypass: 画面右上。DAW 側のバイパスでも同じ。

### マクロコントロール

ワンノブの上に、コミュニティで要望の多かった微調整用マクロを載せてある。下段のミニノブ（ドラッグ／ホイール、ダブルクリックで初期値）とテキスト切り替えで操作する。全て DAW のオートメーション対象。

- Mix: ドライ／ウェットのブレンド（0〜100%）。0 で完全ドライ。
- Space: リバーブとディレイの量（0〜100%）。空間系が強すぎる／弱すぎる時の調整用。
- Riser: ノイズ・シェパード・周波数シフターの量（0〜100%）。0 で生成系ライザーが消える。
- Filter: フィルタスイープの深さ（0〜100%）。0 でスイープ無効。
- Low Keep: ドライの低域（110Hz 以下）を並列で混ぜる量（0〜100%）。キックの芯を残したまま上だけ細らせたい時に。
- Output: −24〜+12dB の出力トリム。
- Curve: ノブの効き方。Natural（前半から効く）／Linear（1:1）／Late（前半は緩やか）。
- Sync: ディレイの音価。付点8分／8分／4分／付点4分／16分／8分3連。
- Dir: Rise（通常のビルドアップ）／Fall（ローパスが閉じていき、ライザーも下降するダウンリフター方向）。
- Match: Level Match。スイープで失われる音量を自動補正して、ビルドアップ中の音量感を保つ（初期値 On）。
- Freeze: リバーブとディレイの残響を保持する。DJ のトランジションでテールを伸ばしたい時に。
- DROP: Intensity を即座に 0 へ。RANDOM: プリセットとマクロをランダム化（定番化した音から逃げる用）。

デモ音源（`dist/demo/`）は 150BPM のハードスタイル風ループに、2小節ドライ→4小節かけて 0→110%→7小節目で 0% にスナップ、という流れをプリセットごとにレンダリングしたもの。

## インストール

配布は Ferritron 版（Ztraqto の Ferritron フレームワーク、Rust）に一本化してある。エディタは HTML/JS（WebView2 で表示）。DAW のプリセットブラウザ用にファクトリープリセットも入っている。

### Windows（`dist/windows/`）

- CLAP: `CATAPULT.clap` と `WebView2Loader.dll` を `C:\Program Files\Common Files\CLAP\` に置く。WebView2Loader.dll はプラグインと同じフォルダに無いと読み込めない（WebView2 ランタイム自体は Windows 11 に標準搭載、Windows 10 でも大抵入っている）。
- VST3: `CATAPULT.vst3` フォルダごと `C:\Program Files\Common Files\VST3\` に置く。WebView2Loader.dll はバンドル内の `Contents\x86_64-win\` に入れてある。

### Linux（`dist/linux/`）

Ferritron は Linux のエディタ未対応なので、Linux 版は音だけ出る（パラメータは DAW 側の汎用 UI で操作）。CLAP は `~/.clap/`、VST3 は `~/.vst3/` へ。

直書き版（CLAP/VST3 API を直接叩いたラッパー）はソースツリーの `plugin/` に残してあるが、配布とテストの対象からは外した。GUI のデザイン確認用スクリーンショット（`dist/demo/gui_*.png`）はこの直書き版の描画で、Web エディタも同じレイアウト・配色・フォントに合わせてある。

## ソースからビルド

DSP コアは `src/endless_grin.h`（ヘッダオンリー C++17、依存なし）。

```sh
# DSP テストとデモ生成
g++ -O2 -std=c++17 -o /tmp/egrin_test tools/dsp_test.cpp && /tmp/egrin_test
g++ -O2 -std=c++17 -o /tmp/egrin_demo tools/render_demo.cpp && /tmp/egrin_demo out

# Ferritron 版（要 Rust、CLAP_SDK_DIR / VST3_SDK_DIR）
cd ferritron
cargo test
cargo ferritron bundle catapult
# Windows 向け（posix スレッドモデルの MinGW が必要）
CARGO_TARGET_X86_64_PC_WINDOWS_GNU_LINKER=x86_64-w64-mingw32-gcc-posix \
CC_x86_64_pc_windows_gnu=x86_64-w64-mingw32-gcc-posix \
CXX_x86_64_pc_windows_gnu=x86_64-w64-mingw32-g++-posix \
cargo ferritron bundle catapult --target x86_64-pc-windows-gnu
```

Ferritron は `deps/ferritron` のローカルチェックアウト（rev 33a17e0）を使う。Windows-GNU で libstdc++ を静的リンクするための小さなパッチが `ferritron-build` と `ferritron-vst3` の build.rs に入っている。これが無いと DAW 機に MinGW のランタイム DLL が要る。

## テスト結果（2026-12-11 実測）

DSP 単体テスト（`tools/dsp_test.cpp`）: 全項目パス。

- 0% ヌル: max|out−in| = 0
- Halfway Up 100%: 60Hz が −66.0dB、12kHz が −2.2dB。40% でも 60Hz は −64.4dB（前半から効くカーブ）
- マクロ実測: Mix=0 で完全ドライ、Filter=0 で 60Hz が −3.8dB まで回復、Low Keep=100 で 60Hz が +1.1dB、Space=0 で残響ゼロ、Riser=0 で無音入力が無音のまま
- Level Match: 広帯域ノイズの RMS が 0% と 80% で +1.9dB 差（補正なしの固定メイクアップより安定）
- Freeze: 入力停止後 3〜4 秒時点の残響 RMS が通常時 0.000001 に対して 0.074 を維持
- Fall モード: 12kHz が −108dB、60Hz は −1.3dB（上だけ閉じる）
- Curve Late: 40% 時点の 200Hz が Natural の −32.6dB に対して −6.2dB
- Warm Up 100%: 400Hz が +3.1dB、60Hz が −35.3dB
- ノイズライザー（無音入力）: 100% で RMS 0.181、40% で 0.024
- シェパードトーン: 880Hz 帯域のエネルギーが 70 倍の範囲で循環
- 周波数シフター: 4kHz トーン（Tightrope 65%）で 4.06〜4.24kHz 帯域にシフト成分を確認（Soft ではほぼゼロ）
- Breaking Point / Tightrope: 110% で RMS 0.000（完全無音）
- デモ音源の帯域推移（Breaking Point）: 低域（40〜150Hz）の割合が 78% → クライマックスで 0.9% まで低下し、高域が 77% を占める
- 過大入力（振幅2.5）でもピーク 0.503 で頭打ち
- CPU: ステレオ10秒を 582ms で処理（実時間の 5.8%）

Ferritron 版は Harness テスト7件パス（0% ヌル、低域除去、110% ダック、無音からのライザー生成、マクロ込みステート往復、モノラルバス、メモリ増加なし）。直書き版のホストテスト（14パラメータ、0% ヌル、60Hz 減衰、サンプル精度オートメーション、ステート保存・復元、GUI 生成）も全項目パス。DSP 単体テストは28件。

メモリリーク検証（2026-12-11）: DSP コアは ASan+LSan で生成・破棄300回と10分間のパラメータ操作でもリーク報告なし、RSS は平坦（96kHz への切替でバッファが一度だけ約1.6MB 増える）、process() 中の確保はゼロ回。CLAP 版は生成・破棄100回（activate 2回ずつ、ステート往復、GUI スナップショット込み）でリークなし。VST3 版も LSan クリーン。この過程で直書き版の潜在バグ2件を発見・修正した（CLAP の start/stop_processing 未設定、VST3 エディタ View の参照カウント過剰）。

Windows バイナリは PE のエクスポート（`clap_entry` / `GetPluginFactory`）と依存 DLL を確認しただけ。実機の DAW での動作確認はまだ。FL Studio 等で読み込んで、まず 0% で音が変わらないこと、100% で低音が消えることを確かめてほしい。

## ライセンス

DSP コアと直書きラッパーは自作。Ferritron は MIT OR Apache-2.0。CLAP ヘッダは MIT、VST3 SDK は Steinberg のライセンス（SDK 自体は同梱していない）。GUI のフォントは Inter（Rasmus Andersson、SIL Open Font License 1.1）で、Light / Medium にインスタンス化して Latin 文字だけにサブセットし埋め込んでいる。
