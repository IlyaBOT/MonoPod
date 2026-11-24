#include "UsbMassStorage.h"

UsbMassStorageService usbStorage;

#if FEATURE_USB_MSC
#include "Display.h"
#include "IpodIdentity.h"
#include "Library.h"
#include "Settings.h"
#include "SyncMode.h"
#include "UI.h"
#include "UsbMscBlockIo.h"
#include "WiFiSync.h"
#if !EXCLUDE_BAD_APPLE_EASTEREGG
#include "BadApple.h"
#endif
#include <SD.h>
#include <SPI.h>
#include <SdFat.h>
#include <USB.h>
#include <atomic>
#include <esp32-hal-tinyusb.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <tusb.h>

namespace {
using UsbMscBlockIo::BLOCK_BYTES;
constexpr uint8_t kSyncCache10 = 0x35;
constexpr uint8_t kSyncCache16 = 0x91;

// Only the sketch loop mounts the FAT volume or changes who owns the card.
// TinyUSB callbacks operate on raw sectors behind the same lock used to close it.
SemaphoreHandle_t rawLock = nullptr;
SdCardFactory rawFactory;
SdCard* rawCard = nullptr;
std::atomic<uint32_t> readySectors{0};
std::atomic<bool> preparing{false};
std::atomic<bool> ejectRequested{false};
bool removalPrevented = false; // only accessed by TinyUSB callbacks or under rawLock
bool hostOwnsMedia = false;
bool blockedUntilDetach = false;
bool usbStarted = false;
#if MONOPOD_EXPERIMENTAL_APPLE_IDENTITY
UsbMode bootMode;
bool legacyUsbIdentity = false;
#endif

bool ensureDir(const char* path) {
  if (!SD.exists(path)) return SD.mkdir(path);
  File dir = SD.open(path);
  return dir && dir.isDirectory();
}

bool prepareLegacyVolume() {
  if (!ensureDir("/iPod_Control") ||
      !ensureDir("/iPod_Control/Device") ||
      !ensureDir("/iPod_Control/iTunes") ||
      !ensureDir("/iPod_Control/Music")) return false;

  constexpr char path[] = "/iPod_Control/Device/SysInfo";
  if (SD.exists(path)) return true;

  // 4th-generation layout for legacy disk-based library managers. Preserve
  // an existing host-owned SysInfo and any iTunesDB or music directory.
  constexpr char temporary[] = "/iPod_Control/Device/.monopod-sysinfo.tmp";
  char contents[160];
  const int bytes = snprintf(contents, sizeof(contents),
      "ModelNumStr: M9268\r\nFirewireGuid: 0x%s\r\niPodFamily: 0x00000004\r\n", IpodIdentity::guid());
  if (bytes <= 0 || size_t(bytes) >= sizeof(contents)) return false;
  File file = SD.open(temporary, FILE_WRITE);
  if (!file) return false;
  const bool wrote = file.write(reinterpret_cast<const uint8_t*>(contents), bytes) == size_t(bytes);
  file.flush();
  file.close();
  if (wrote && SD.rename(temporary, path)) return true;
  SD.remove(temporary);
  return false;
}

uint16_t describeMsc(uint8_t* dest, uint8_t* interfaceNumber) {
  const uint8_t endpoint = tinyusb_get_free_duplex_endpoint();
  if (!endpoint) return 0;
  const uint8_t label = tinyusb_add_string_descriptor("MonoPod microSD");
  const uint8_t descriptor[] = {
    TUD_MSC_DESCRIPTOR(*interfaceNumber, label, endpoint, uint8_t(endpoint | 0x80), CFG_TUD_ENDPOINT_SIZE)
  };
  ++*interfaceNumber;
  memcpy(dest, descriptor, sizeof(descriptor));
  return sizeof(descriptor);
}

bool notReady(uint8_t lun) {
  if (preparing.load() && !ejectRequested.load()) {
    tud_msc_set_sense(lun, SCSI_SENSE_NOT_READY, 0x04, 0x01); // becoming ready
  } else {
    tud_msc_set_sense(lun, SCSI_SENSE_NOT_READY, 0x3A, 0x00); // no medium
  }
  return false;
}

bool lockReadyCard() {
  if (!rawLock || xSemaphoreTake(rawLock, portMAX_DELAY) != pdTRUE) return false;
  if (readySectors.load() && rawCard) return true;
  xSemaphoreGive(rawLock);
  return false;
}

int32_t transfer(uint8_t lun, bool write, uint32_t lba, uint32_t offset, void* data, uint32_t bytes) {
  if (lun || !lockReadyCard()) {
    notReady(lun);
    return -1;
  }
  int32_t result = -1;
  if (!data || !UsbMscBlockIo::validRange(readySectors.load(), lba, offset, bytes)) {
    tud_msc_set_sense(lun, SCSI_SENSE_ILLEGAL_REQUEST, 0x21, 0x00); // LBA out of range
  } else if (!UsbMscBlockIo::transfer(*rawCard, write, lba, offset, static_cast<uint8_t*>(data), bytes)) {
    tud_msc_set_sense(lun, SCSI_SENSE_MEDIUM_ERROR, write ? 0x0C : 0x11, 0x00);
  } else {
    result = static_cast<int32_t>(bytes);
  }
  xSemaphoreGive(rawLock);
  return result;
}

bool flushMedium(uint8_t lun, bool eject) {
  if (lun || !lockReadyCard()) return notReady(lun);
  bool ok = false;
  if (eject && removalPrevented) {
    tud_msc_set_sense(lun, SCSI_SENSE_ILLEGAL_REQUEST, 0x53, 0x02);
  } else if (!rawCard->syncDevice()) {
    tud_msc_set_sense(lun, SCSI_SENSE_MEDIUM_ERROR, 0x0C, 0x00);
  } else {
    if (eject) {
      // Stop accepting raw I/O before acknowledging the host's eject command.
      readySectors.store(0);
      ejectRequested.store(true);
    }
    ok = true;
  }
  xSemaphoreGive(rawLock);
  return ok;
}

void restoreLocalVolume() {
  // Clear readiness and wait for the last callback before SD.begin can touch SPI.
  xSemaphoreTake(rawLock, portMAX_DELAY);
  readySectors.store(0);
  removalPrevented = false;
  if (rawCard) {
    rawCard->end();
    rawCard = nullptr;
  }
  xSemaphoreGive(rawLock);
  hostOwnsMedia = false;
  ejectRequested.store(false);
  syncMode.leave(SyncTransport::UsbMsc);
  if (media.begin(false)) {
    media.rescan(true);
    display.reloadTheme();
  }
  ui.begin();
}
}

extern "C" {
uint8_t tud_msc_get_maxlun_cb() { return 0; }

void tud_msc_inquiry_cb(uint8_t, uint8_t vendor[8], uint8_t product[16], uint8_t revision[4]) {
  memcpy(revision, "1.0 ", 4);
#if MONOPOD_EXPERIMENTAL_APPLE_IDENTITY
  if (legacyUsbIdentity) {
    memcpy(vendor, "Apple   ", 8);
    memcpy(product, "iPod            ", 16);
    return;
  }
#endif
  memcpy(vendor, "MonoPod ", 8);
  memcpy(product, "microSD Storage ", 16);
}

bool tud_msc_test_unit_ready_cb(uint8_t lun) {
  return (!lun && readySectors.load()) || notReady(lun);
}

void tud_msc_capacity_cb(uint8_t lun, uint32_t* blocks, uint16_t* blockSize) {
  *blocks = lun ? 0 : readySectors.load();
  *blockSize = *blocks ? BLOCK_BYTES : 0;
}

bool tud_msc_is_writable_cb(uint8_t lun) {
  return !lun && readySectors.load() != 0;
}

int32_t tud_msc_read10_cb(uint8_t lun, uint32_t lba, uint32_t offset, void* data, uint32_t bytes) {
  return transfer(lun, false, lba, offset, data, bytes);
}

int32_t tud_msc_write10_cb(uint8_t lun, uint32_t lba, uint32_t offset, uint8_t* data, uint32_t bytes) {
  return transfer(lun, true, lba, offset, data, bytes);
}

bool tud_msc_start_stop_cb(uint8_t lun, uint8_t powerCondition, bool start, bool loadEject) {
  if (powerCondition) return true;
  if (start) return !loadEject || tud_msc_test_unit_ready_cb(lun);
  return flushMedium(lun, loadEject);
}

bool tud_msc_prevent_allow_medium_removal_cb(uint8_t lun, uint8_t prohibitRemoval, uint8_t) {
  if (lun || !lockReadyCard()) return notReady(lun);
  removalPrevented = prohibitRemoval != 0;
  xSemaphoreGive(rawLock);
  return true;
}

int32_t tud_msc_scsi_cb(uint8_t lun, const uint8_t scsi[16], void*, uint16_t) {
  if (scsi[0] == kSyncCache10 || scsi[0] == kSyncCache16)
    return flushMedium(lun, false) ? 0 : -1;
  tud_msc_set_sense(lun, SCSI_SENSE_ILLEGAL_REQUEST, 0x20, 0x00);
  return -1;
}
}

void UsbMassStorageService::begin() {
  rawLock = xSemaphoreCreateMutex();
  if (!rawLock) {
    MONOPOD_LOG.println("USB MSC: no lock, storage interface disabled");
  } else if (tinyusb_enable_interface(USB_INTERFACE_MSC, TUD_MSC_DESC_LEN, describeMsc) != ESP_OK) {
    MONOPOD_LOG.println("USB MSC: interface initialization failed");
    vSemaphoreDelete(rawLock);
    rawLock = nullptr;
  }
  USB.manufacturerName("MonoPod Project");
  USB.productName("MonoPod");
#if MONOPOD_EXPERIMENTAL_APPLE_IDENTITY
  bootMode = settings.data.usbMode;
  legacyUsbIdentity = bootMode == UsbMode::ITunes;
  if (legacyUsbIdentity) {
    USB.VID(0x05AC);
    USB.PID(0x1203);
    USB.manufacturerName("Apple");
    USB.productName("iPod");
    USB.usbClass(0);
    USB.usbSubClass(0);
    USB.usbProtocol(0);
    USB.webUSB(false);
  }
#endif
  USB.serialNumber(IpodIdentity::guid());
  preparing.store(rawLock && media.sdOK());
  usbStarted = USB.begin();
  if (!usbStarted) MONOPOD_LOG.println("USB OTG: device initialization failed");
}

bool UsbMassStorageService::busy() const { return hostOwnsMedia; }
bool UsbMassStorageService::attached() const { return usbStarted && tud_connected(); }

void UsbMassStorageService::loop() {
  if (!usbStarted || !rawLock) return;
  if (!tud_mounted()) {
    if (hostOwnsMedia) restoreLocalVolume();
    blockedUntilDetach = false;
    preparing.store(media.sdOK());
    return;
  }
  if (ejectRequested.load()) {
    restoreLocalVolume();
    blockedUntilDetach = true;
    preparing.store(false);
    return;
  }
  if (hostOwnsMedia || blockedUntilDetach || syncMode.active() || wifiSync.active() || wifiSync.pending()) return;
#if !EXCLUDE_BAD_APPLE_EASTEREGG
  if (badApple.active()) return;
#endif
  if (!media.sdOK()) {
    preparing.store(false);
    return;
  }
#if MONOPOD_EXPERIMENTAL_APPLE_IDENTITY
  const UsbMode mode = bootMode;
#else
  const UsbMode mode = settings.data.usbMode;
#endif
  // Release the decoder before preparing the FAT directory or exporting SD.
  if (!syncMode.enter(SyncTransport::UsbMsc)) return;
  if (mode == UsbMode::ITunes && !prepareLegacyVolume()) {
    preparing.store(false);
    blockedUntilDetach = true;
    syncMode.leave(SyncTransport::UsbMsc);
    ui.notify("Legacy USB setup failed");
    return;
  }
  ui.loop(); // render the warning once, before the raw card may use SPI
  const uint32_t clock = media.mountedFrequency();
  media.eject();
  rawCard = rawFactory.newCard(SdSpiConfig(Config::PIN_SD_CS, SHARED_SPI, clock, &SPI));
  const uint32_t sectors = rawCard && !rawCard->errorCode() ? rawCard->sectorCount() : 0;
  if (!sectors) {
    preparing.store(false);
    restoreLocalVolume();
    blockedUntilDetach = true;
    ui.notify("SD error: USB unavailable");
    return;
  }

  hostOwnsMedia = true;
  readySectors.store(sectors);
  preparing.store(false);
  MONOPOD_LOG.printf("USB MSC: %lu sectors, mode=%u\n",
      (unsigned long)sectors, (unsigned)mode);
}
#endif
