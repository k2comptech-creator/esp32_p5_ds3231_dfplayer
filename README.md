**Program Arduino IDE ESP32 Jadwal Waktu Salat Digital P5 64×32** dengan konfigurasi sesuai pilihan yang telah ditentukan.

**ESP32_Jadwal_Shalat_P5_64x32.ino**

Arduino IDE • 488 baris kode • C++

Tersedia

Unduh kode ESP32 lengkap (.ino)⁠

## **1. Fitur program**

| Fitur             | Implementasi                                      |
| ----------------- | ------------------------------------------------- |
| Jam digital       | RTC DS3231                                        |
| Jadwal salat      | Subuh, Zuhur, Asar, Magrib, Isya                  |
| Metode            | Kriteria hisab Kemenag                            |
| Panel             | HUB75 P5 64×32                                    |
| Web server        | ESP32 Access Point                                |
| Pengaturan lokasi | Latitude dan longitude                            |
| Sinkronisasi RTC  | Tombol web browser                                |
| Buzzer            | Beep pergantian jam dan waktu salat               |
| DFPlayer          | Adzan, pengumuman, audio                          |
| Relay             | Mengaktifkan jalur amplifier ketika audio diputar |
| Penyimpanan       | Preferences ESP32                                 |

Tampilan panel akan bergantian setiap 5 detik antara jam digital, jadwal tiga waktu salat pertama, dan jadwal Magrib serta Isya.

## **2. Diagram koneksi perangkat**

[Lập Trình ESP32,Arduino LED MATRIX P5 – Linh Kiện Điện tử HdShop](https://images.openai.com/static-rsc-4/2VrpH-v2lGooH0Rcuf8ZJxouLV94ZvjX8cWlgAHFBA-cS5J5Gl0R_LAPuaru1U8yRtNFMlDrxkCeoW3rZKeUwDz8VeFRblAKvdmfuw3Z0bz1hl88-Wrrhl93uNAiHu_2VNddcsakrvG7IKlcHRZEqSHqoWgtk30eyv786GsVvGI?purpose=inline)

[linhkienhdshop.com](https://linhkienhdshop.com/blogs/lap-trinh-esp32-iot/lap-trinh-esp32-arduino-led-matrix-p5?utm_source=chatgpt.com)

https://app.cirkitdesigner.com/project/9d88e67e-792b-49e2-8d9a-626b8b686cb5
<img width="819" height="426" alt="image" src="https://github.com/user-attachments/assets/5c041e54-b01b-478f-8b5d-207e206358f6" />


### **A. Koneksi ESP32 ke 74HCT245**

| ESP32  | 74HCT245 | HUB75         |
| ------ | -------- | ------------- |
| GPIO13 | A1       | R1 melalui Y1 |
| GPIO14 | A2       | G1 melalui Y2 |
| GPIO27 | A3       | B1 melalui Y3 |
| GPIO26 | A4       | R2 melalui Y4 |
| GPIO25 | A5       | G2 melalui Y5 |
| GPIO23 | A6       | B2 melalui Y6 |
| GPIO5  | A7       | A melalui Y7  |
| GPIO2  | A8       | B melalui Y8  |

Konfigurasi 74HCT245:

- VCC = 5V.
- GND = GND.
- DIR = HIGH (arah A ke B).
- OE aktif LOW.
- Input A berasal dari ESP32.
- Output B menuju konektor HUB75.

Gunakan kapasitor bypass 100 nF dekat IC.

### **B. Koneksi HUB75 langsung**

| ESP32  | HUB75 |
| ------ | ----- |
| GPIO4  | C     |
| GPIO19 | D     |
| GPIO18 | CLK   |
| GPIO15 | LAT   |
| GPIO12 | OE    |
| GND    | GND   |

Untuk panel 64×32, alamat A dan B digunakan untuk pemindaian baris 1/16. C dan D tidak digunakan untuk pemilihan baris pada konfigurasi ini.

Untuk penambahan IC 74HCT245 kedua, **konfigurasi GPIO ESP32 tetap sama**. Yang berubah adalah jalur fisiknya: sekarang seluruh 13 sinyal HUB75 melewati dua IC 74HCT245 sebelum menuju panel P5.

Pembagiannya:

- **IC 1:** R1, G1, B1, R2, G2, B2, A, B.
- **IC 2:** C, D, CLK, LAT, OE.


(Kode versi 2 IC selesai diperbarui)

**ESP32_Jadwal_Shalat_P5_64x32_2x74HCT245.ino**

Arduino IDE · 2 IC 74HCT245

[Unduh kode terbaru]\(sandbox:/mnt/data/ESP32_Jadwal_Shalat_P5_64x32_2x74HCT245.ino)

### Mapping GPIO terbaru

| Sinyal HUB75 | GPIO ESP32 | IC   |
| ------------ | ---------- | ---- |
| R1, G1, B1   | 13, 14, 27 | IC 1 |
| R2, G2, B2   | 26, 25, 23 | IC 1 |
| A, B         | 5, 2       | IC 1 |
| C, D         | 4, 19      | IC 2 |
| CLK          | 18         | IC 2 |
| LAT          | 15         | IC 2 |
| OE           | 12         | IC 2 |


**Penting:** Program tidak memerlukan perubahan algoritma driver HUB75 karena library tetap mengirimkan sinyal melalui GPIO yang sama. Perubahan utamanya adalah jalur fisik semua sinyal HUB75 sekarang melewati dua IC.

Sebelum menyalakan perangkat, perhatikan GPIO 2, 5, 12, dan 15 yang merupakan pin konfigurasi boot ESP32. Pastikan rangkaian tidak memaksakan level logika yang mengganggu proses boot.

### **C. RTC DS3231**

| DS3231 | ESP32  |
| ------ | ------ |
| VCC    | 3.3V   |
| GND    | GND    |
| SDA    | GPIO21 |
| SCL    | GPIO22 |

### **D. DFPlayer Mini**

| DFPlayer | ESP32                       |
| -------- | --------------------------- |
| TX       | GPIO16 (RX2)                |
| RX       | GPIO17 (TX2)                |
| VCC      | 5V sesuai spesifikasi modul |
| GND      | GND                         |
| SPK_1    | Speaker (+)                 |
| SPK_2    | Speaker (-)                 |

GPIO17 menuju RX DFPlayer sebaiknya menggunakan resistor seri sekitar 1 kΩ.

Speaker terhubung langsung ke SPK_1 dan SPK_2 DFPlayer, bukan ke GPIO ESP32.

### **E. Relay dan buzzer**

| Komponen  | ESP32  |
| --------- | ------ |
| IN Relay  | GPIO32 |
| IN Buzzer | GPIO33 |

Kontak relay:

**Terminal relay**

COM

Terminal eksternal jalur amplifier

NO

Terminal eksternal jalur amplifier

Relay digunakan sebagai kontak sakelar eksternal. Amplifier dan catu dayanya tidak termasuk dalam rangkaian ESP32. Penanganan jalur tegangan listrik harus dilakukan teknisi atau orang dewasa yang kompeten.

**Perhatian boot ESP32:** GPIO2, GPIO5, GPIO12, dan GPIO15 merupakan pin strapping. Periksa kondisi logika saat ESP32 dinyalakan atau di-reset. Khusus GPIO12, pastikan rangkaian OE panel tidak menarik pin ke HIGH saat boot. Jika terjadi kegagalan boot, diperlukan isolasi atau penyesuaian rangkaian.

## **3. Instalasi Arduino IDE**

Pasang library berikut melalui Library Manager.

| Library  | Nama pencarian              |
| -------- | --------------------------- |
| HUB75    | ESP32-HUB75-MatrixPanel-DMA |
| RTC      | RTClib                      |
| Audio    | DFRobotDFPlayerMini         |
| Graphics | Adafruit GFX Library        |

Gunakan board **ESP32 Dev Module**.

Pengaturan yang disarankan:

- Board: ESP32 Dev Module
- Upload Speed: 115200
- Flash Frequency: 40 MHz
- Partition Scheme: Default
- Port: COM sesuai ESP32

Referensi konfigurasi HUB75 menggunakan library DMA dapat dilihat pada [dokumentasi ESP32-HUB75-MatrixPanel-DMA](https://github.com/mrcodetastic/ESP32-HUB75-MatrixPanel-DMA/blob/master/README.md?plain=1\&utm_source=chatgpt.com).

## **4. Pengaturan file audio DFPlayer**

Siapkan microSD yang berisi folder `MP3`.

**Struktur microSD**

**MP3**

`0001.mp3` — Adzan umum

`0002.mp3` — Adzan Subuh

`0003.mp3` — Pengumuman

Program menggunakan:

- Track 0001 untuk adzan Zuhur, Asar, Magrib, Isya.
- Track 0002 untuk adzan Subuh.
- Track 0003 untuk pengumuman melalui web browser.

Durasi aktif relay default 150 detik. Sesuaikan dengan durasi audio yang digunakan.

## **5. Mengakses web browser**

Setelah ESP32 dinyalakan:

## **Wi-Fi ESP32**

Nama Wi-Fi\
**JADWAL-SHALAT-ESP32**

Password awal

**shalat123**

IP Address

# **192.168.4.1**

&#x20;Salin alamat web

Langkah penggunaan:

1. Hubungkan HP atau laptop ke Wi-Fi ESP32.
2. Buka Chrome atau browser lainnya.
3. Masukkan alamat `http://192.168.4.1`.
4. Masukkan latitude dan longitude.
5. Pilih zona waktu.
6. Tekan Simpan Koordinat.
7. Tekan Sinkronkan RTC dari waktu perangkat ini.
8. Periksa jadwal salat yang ditampilkan.

Contoh koordinat awal Malang:

- Latitude: `-7.9666`
- Longitude: `112.6326`
- Zona waktu: `7`

## **6. Metode perhitungan waktu salat**

Program menggunakan pendekatan astronomi dengan parameter berikut:

| Waktu    | Parameter            |
| -------- | -------------------- |
| Subuh    | Matahari -20°        |
| Zuhur    | Tengah hari matahari |
| Asar     | Mazhab Syafi'i       |
| Magrib   | Matahari -0,833°     |
| Isya     | Matahari -18°        |
| Ihtiyath | Tambahan 2 menit     |

Kriteria Subuh -20° sesuai penjelasan Kementerian Agama.&#x20;

[image](https://www.google.com/s2/favicons?domain=https://sulteng.kemenag.go.id\&sz=32)

Kemenag Sulawesi Tengah+2



**Catatan akurasi:** perhitungan di dalam program merupakan pendekatan offline berdasarkan kriteria tersebut, bukan salinan algoritma resmi SIHAT Kemenag. SIHAT menggunakan data hisab dan ephemeris resmi. Karena itu, jadwal perlu dibandingkan dengan jadwal Kemenag kabupaten/kota sebelum digunakan sebagai penunjuk waktu ibadah.&#x20;

[image](https://www.google.com/s2/favicons?domain=https://sihat.kemenag.go.id\&sz=32)

Sistem Informasi Hisab Rukyat+2



## **7. Urutan pengujian perangkat**

Saya menyarankan pengujian dilakukan bertahap.

- ESP32 berhasil menyala dan membuat Wi-Fi AP.
- RTC DS3231 terbaca.
- Sinkronisasi RTC melalui browser berhasil.
- Koordinat dapat disimpan.
- Jadwal salat muncul di halaman web.
- Panel P5 menampilkan jam digital.
- Panel P5 menampilkan kelima jadwal salat secara bergantian.
- Buzzer berbunyi ketika pergantian jam.
- Buzzer berbunyi ketika memasuki waktu salat.
- DFPlayer memutar file adzan.
- Relay bekerja ketika audio diputar.
- Relay kembali OFF setelah waktu yang ditentukan.

## **8. Pengembangan berikutnya yang saya rekomendasikan**

Ada beberapa fitur yang belum dimasukkan ke versi awal ini dan bisa menjadi pengembangan berikutnya:

1. **Hitung mundur iqamah:** waktu tunggu setelah adzan, dengan durasi berbeda setiap salat.
2. **Mode Jumat:** mengganti jadwal Zuhur dengan informasi salat Jumat.
3. **Informasi tanggal Hijriah:** ditampilkan bergantian dengan tanggal Masehi.
4. **Pengaturan volume dan durasi audio:** langsung melalui browser.
5. **Kalibrasi jadwal:** koreksi menit setiap waktu salat melalui web.

**File utama:** Unduh ESP32 Jadwal Salat P5 64×32⁠

Kelima fitur sudah saya tambahkan ke program ESP32 sebelumnya. Program tetap menggunakan GPIO yang sudah disepakati, panel P5 64×32, RTC DS3231, DFPlayer Mini, relay, dan buzzer.

**ESP32 Jadwal Salat P5 – Versi Pengembangan**

Arduino IDE • 637 baris kode

Diperbarui

Unduh kode lengkap ESP32 (.ino)⁠

## **1. Fitur yang ditambahkan**

| No. | Fitur                | Cara kerja                                      |
| --- | -------------------- | ----------------------------------------------- |
| 1   | Hitung mundur iqamah | Dimulai setelah timer audio adzan selesai       |
| 2   | Mode Jumat           | Label Zuhur diganti menjadi Jumat               |
| 3   | Tanggal Hijriah      | Ditampilkan bergantian dengan tanggal Masehi    |
| 4   | Volume audio         | Diatur melalui browser, skala 0–30              |
| 5   | Durasi audio         | Pengaturan durasi relay melalui browser         |
| 6   | Kalibrasi jadwal     | Koreksi setiap waktu salat -30 sampai +30 menit |

## **2. Pengaturan iqamah**

Durasi awal sudah disediakan dan dapat diubah melalui browser.

| Waktu salat | Iqamah awal |
| ----------- | ----------- |
| Subuh       | 10 menit    |
| Zuhur/Jumat | 10 menit    |
| Asar        | 10 menit    |
| Magrib      | 10 menit    |
| Isya        | 10 menit    |

Contoh alur:

**WAKTU SALAT TIBA**

Buzzer berbunyi

**DFPLAYER MEMUTAR ADZAN**

Relay mengaktifkan jalur amplifier

**AUDIO SELESAI MENURUT TIMER**

Relay kembali OFF

**HITUNG MUNDUR IQAMAH**

# **10:00**

Contoh waktu tunggu

**IQAMAH SELESAI**

Hitung mundur berhenti

Catatan: versi ini menggunakan timer durasi audio yang diatur pengguna, bukan deteksi otomatis status selesai DFPlayer melalui pin BUSY. Karena itu, atur durasi sesuai panjang rekaman adzan.

## **3. Mode Jumat**

Pada hari Jumat, apabila Mode Jumat diaktifkan:

- Tampilan jadwal Zuhur berubah menjadi **JUMAT**.
- Halaman panel menampilkan informasi SALAT JUMAT.
- Jadwal waktu Zuhur tetap menjadi acuan waktu pemicu alarm dan audio.

Mode ini dapat diaktifkan atau dinonaktifkan melalui web browser.

## **4. Tanggal Hijriah**

Panel P5 sekarang memiliki empat halaman tampilan yang bergantian setiap 5 detik.

# **10:25**

**SUB 04:xx**

13/12/2026

# **JADWAL SALAT**

SUB • ZHR • ASR

# **JADWAL SALAT**

MGR • ISY

# **TGL HIJRIAH**

Tanggal / Bulan / Tahun

Tanggal Masehi

Ilustrasi susunan tampilan, bukan hasil pembacaan perangkat.

Perhitungan Hijriah menggunakan kalender tabular secara offline. Tanggalnya bisa berbeda satu hari dari penetapan resmi Kemenag.

## **5. Kalibrasi jadwal salat**

Pengaturan tersedia untuk masing-masing waktu:

| Waktu  | Koreksi awal |
| ------ | ------------ |
| Subuh  | 0 menit      |
| Zuhur  | 0 menit      |
| Asar   | 0 menit      |
| Magrib | 0 menit      |
| Isya   | 0 menit      |

- Nilai `+2` berarti waktu ditambah 2 menit.
- Nilai `-2` berarti waktu dikurangi 2 menit.
- Nilai `0` berarti menggunakan hasil perhitungan dasar.

Pengaturan tersimpan di memori ESP32 dan tetap tersedia setelah perangkat dimatikan.

## **6. Catatan pengujian**

Sebelum digunakan secara permanen, perhatikan tiga hal:

1. Cocokkan hasil jadwal dengan jadwal resmi Kemenag setempat.
2. Atur durasi audio agar relay tidak memutus jalur amplifier sebelum rekaman selesai.
3. Uji penghitungan iqamah dengan waktu simulasi terlebih dahulu.

Fitur password berhasil ditambahkan

Program **ESP32_Jadwal_Shalat_P5_64x32.ino** sudah diperbarui dengan fitur autentikasi browser.

**Unduh program terbaru**

ESP32_Jadwal_Shalat_P5_64x32.ino⁠

File Arduino IDE (.ino)

### **Pengaturan login**

| Keterangan       | Password   |
| ---------------- | ---------- |
| Username         | `admin`    |
| Password awal    | `12345678` |
| Password darurat | `88888888` |

### **Fitur yang ditambahkan**

1. Saat membuka `192.168.4.1`, browser meminta username dan password.
2. Setelah berhasil login, halaman pengaturan dapat dibuka.
3. Tersedia kolom **Password Baru** dan tombol **Simpan Password Baru**.
4. Password baru harus 8–32 karakter.
5. Password tersimpan di memori permanen ESP32 (Preferences), sehingga tidak hilang ketika listrik dimatikan.
6. Password darurat `88888888` tetap dapat digunakan jika password utama terlupa.

### **Cara menggunakan**

1. Hubungkan HP atau laptop ke Wi-Fi `JADWAL-SHALAT-ESP32`.
2. Buka browser dan akses `192.168.4.1`.
3. Masukkan username `admin` dan password awal `12345678`.
4. Cari bagian **Keamanan Halaman Web**.
5. Masukkan password baru, kemudian klik **Simpan Password Baru**.

**Catatan keamanan:** Password darurat bersifat tetap dan tidak dapat diubah dari halaman web. Simpan informasi ini dengan aman. Autentikasi menggunakan HTTP Basic pada jaringan lokal ESP32, sehingga sebaiknya jangan membuka akses ke jaringan yang tidak tepercaya.

Kode sudah diperbarui, tetapi belum dikompilasi melalui Arduino IDE atau diuji langsung pada perangkat ESP32.
