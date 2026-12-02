# N64コントローラー対応 実装計画

純正の有線N64コントローラー1台をM5StickS3につなぎ、14個のデジタルボタンとアナログスティックのX/Yを扱えるようにする。最初にPlatformIO上のESP-IDF 5.5でJoybusとUSBシリアル出力だけの試作を作る。実機で入力を確認した後、現行のArduinoファームウェアに組み込み、液晶、Webモニター、Coin Trail、USB／BLEキーボードに反映する。

## 対象とビルド構成

- 開発ブランチは `feature/n64-controller`。Joybusの試作は独立した小さなPlatformIOプロジェクトにし、`espressif32@6.12.0` と `framework = espidf` を使う。この組み合わせではESP-IDF 5.5.0を利用できる。 [PlatformIO 6.12.0の対応表](https://github.com/platformio/platform-espressif32/releases/tag/v6.12.0)
- 本体ファームウェアには、Arduinoでビルドする `m5stack-sticks3-n64` を追加し、書き込む環境で使用するコントローラーを選ぶ。既定環境は `m5stack-sticks3` とし、既存の `m5stack-sticks3-ble` も回帰確認する。 [PlatformIO設定](../platformio.ini)
- 初期版は、純正N64コントローラーの入力表示と、現在のUSB／BLE HIDキーボードを使ったデジタル操作までとする。スティックの倒し具合をエミュレーターへ渡すHIDゲームパッド出力は追加検討とする。互換機器、振動パック、コントローラパックは後続候補とする。

## 配線と部品

M5StickS3のHat2-Busを使用する。線色は純正ケーブルの報告例で、延長・交換ケーブルでは製品によって異なる。通電前に、コネクタの端子図とテスターで導通を確認する。N64側の中央端子がDATA。 [M5StackのHat2-Busピン配置](https://docs.m5stack.com/en/core/StickS3#hat2-bus) · [純正ケーブルの配線例](https://github.com/brownan/Gamecube-N64-Controller#hooking-the-n64-to-the-arduino) · [N64コネクタの端子図](https://www.raphnet-tech.com/downloads/M_NGC64_PCB_ENG2.pdf#page=7)

| N64の信号 | 純正ケーブルの色の例 | Hat2-Busの接続先 |
| --- | --- | --- |
| 3.3V電源 | 赤 | `3V3_L2`（13番） |
| GND | 黒 | `GND`（1番） |
| 双方向DATA | 白 | `G7`（8番、GPIO7） |

DATAはオープンドレインで扱う。3.3Vへのプルアップは接続構成に合わせて用意し、既存のプルアップの有無と波形の立ち上がりを確認する。試作ではN64延長ケーブルの受け側、テスター、ロジックアナライザーを使う。ESP-IDF試作では `3V3_L2` の出力を確認してからコントローラーを接続する。Arduinoへの組み込み時は既存の電源初期化を利用する。 [Joybusの実装例](https://docs.joypad.ai/input/n64/) · [電源初期化](../src/main.cpp)

## 実装の順序と合格条件

### 1. ESP-IDFでJoybusを試作する

- ESP-IDF 5.5のRMTで、同じGPIOに送受信を割り当て、オープンドレインでポーリングコマンド `0x01` を送信して応答の4バイトを受け取る。応答は送信終了から数µsで始まるため、送信前に受信を有効にし、コマンドと応答の波形を識別する方式から試す。送信後にDATA線が解放されること、受信バッファの収まり、タイムアウトを確認する。 [ESP-IDF 5.5のRMT仕様](https://docs.espressif.com/projects/esp-idf/en/v5.5/esp32s3/api-reference/peripherals/rmt.html) · [Joybusの波形資料](https://people.eecs.berkeley.edu/~randy/Courses/CS150.S01/Labs/chkpt1.pdf)
- 応答からA、B、Z、START、十字キー4方向、L、R、Cボタン4方向と符号付きのX/Yを取り出す。リセットフラグと予約ビットはボタンの集計から外す。応答なし、長さ異常、波形異常をカウントし、初期のポーリングは既存と同じ約10ms間隔を目安にする。 [応答のビット配置](https://libdragon.dev/ref/group__joybus__commands.html)
- 合格条件は、115200bpsのシリアル出力で全14ボタンの単独押し、代表的な同時押し、スティックの中央・上下左右・斜めを確認できること。波形で応答の先頭から終端まで確認し、連続読み取り中の失敗件数を記録する。無応答でも入力ループが復帰できることを確認する。

### 2. Arduinoに組み込み、表示と操作に反映する

- ESP-IDF試作で取得した波形とシリアル出力を基準に、Arduino core 2.0.17が使うESP-IDF 4.4.7のRMTドライバーに送受信処理を移植する。デコード処理を流用し、同じ配線で応答の先頭から4バイトを取得できることと、読み取りに失敗した後に復帰できることをシリアルで再確認してから、表示と操作につなぐ。 [旧RMTドライバーの仕様](https://docs.espressif.com/projects/esp-idf/en/v4.4.8/esp32s3/api-reference/peripherals/rmt.html)
- [メインループ](../src/main.cpp)と読み取り処理の間に、機種、ボタン、X/Y、入力の有効状態を渡す境界を設ける。一時的な読み取り失敗と切断を区別し、連続失敗が設定したしきい値に達したら全ボタン解放・軸中央を配信する。再接続時は最初の正常な応答から現在の入力を同期する。
- 液晶と[Webモニター](../src/web_page.h)にN64のボタン配置とスティック位置を表示する。[WebSocket配信](../src/web_monitor.cpp)では既存の `seq` とSNESの `mask` の意味を維持し、N64のメッセージに機種と軸、コントローラーの接続状態を加える。軸だけの変化は最新値を一定間隔で送り、ボタンや接続状態の変化は全状態とともに速やかに送る。
- [Coin Trail](../src/game_page.h)のWebSocket入力は、十字キーまたはスティックで左右移動、A／Bでジャンプ、Zでダッシュ、STARTで一時停止・再開とする。コースリセットには画面のボタンを使う。スティックの方向変換にはデッドゾーンと押下・解放で別々のしきい値を設け、中央付近のばたつきを抑える。
- 合格条件は、液晶とブラウザーでボタンおよび軸の変化を確認できること。Wi-Fiやコントローラーの切断でゲーム内の移動が止まり、復帰後に操作できること。短いボタン操作、長押し、WebSocketの再接続、USB EnterとWeb STARTが重なった場合の一時停止も確認する。

### 3. USB／BLEキーボードを組み込む

- [既存のHIDキー変換と状態同期](../src/keyboard_state.h)を利用し、N64用のキー割り当てを追加する。初期案では、十字キーとスティックを矢印、A／Bを `X`／`Z`、STARTを `Enter`、L／Rを `Q`／`W`、Zを `D`、Cボタンの上下左右を `I`／`K`／`J`／`L` に割り当てる。十字キーとスティックが同じ方向を示すときは、対応する矢印キーを一つだけ送る。既存のHIDレポートの同時押し上限は6キーなので、7キー以上の優先順を決め、6キー以内に戻ったときの復帰を確認する。
- 合格条件は、USBとBLEそれぞれでZ・Cボタンを含む入力を確認できること。N64コントローラーの切断やHIDの再接続でキーが押されたままにならず、復帰後に押下中の状態から同期すること。Wi-FiとBLEを同時に使う状態でもJoybusの失敗件数を記録し、無線停止時と比較する。

### 4. SNESの回帰確認と手順の記録

- PlatformIOで `m5stack-sticks3`、`m5stack-sticks3-ble`、`m5stack-sticks3-n64` をビルドする。既存のCoin Trail、USBキーボード状態、BLE接続状態のホストテストを実行する。N64は応答のデコード、軸の符号、短い応答、切断からの同期を回帰テストに追加する。 [既存のテスト実行手順](../README.md#ビルド書き込み)
- 実機確認後にREADMEへN64の配線、ビルド・書き込み、キー割り当て、確認した機器と動作範囲を追記する。SNES実機では液晶、Web、USB／BLEの入力を確認する。

## HIDゲームパッドを追加する判断

iPhoneのDeltaでアナログ操作が必要になった段階で、ゲームパッドの認識を先に試作する。対象のiPhoneとDeltaで、USBまたはBLE経由の試作デバイスがゲームパッドとして表示され、スティックの傾きとZ・Cボタンを割り当てられることを確認してから、本実装の接続方式を決める。 [Deltaのコントローラー対応](https://faq.deltaemulator.com/using-delta/controllers)
