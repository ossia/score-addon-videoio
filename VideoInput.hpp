#pragma once
#include <ossia/sync/frame_timecode_endpoint.hpp>
#include <Device/Protocol/DeviceInterface.hpp>
#include <Device/Protocol/DeviceSettings.hpp>
#include <Device/Protocol/ProtocolFactoryInterface.hpp>
#include <Device/Protocol/ProtocolSettingsWidget.hpp>

#include <Gfx/GfxInputDevice.hpp>

#include <VideoIOSettings.hpp>

#include <memory>
#include <vector>

#include <QStringList>

#include <verdigris>

class QCheckBox;
class QComboBox;
class QFormLayout;
class QLineEdit;
class QVBoxLayout;

namespace Gfx
{
class CaptureControlTree;
}

#if defined(SCORE_HAS_V4L2)
namespace Gfx::V4L2
{
class ControlTree;
}
#endif

#if defined(SCORE_HAS_ARGUS)
namespace Gfx::Argus
{
class ArgusControlTree;
}
#endif

namespace Gfx::VideoIO
{

/**
 * @brief Unified "Direct Video I/O" capture protocol (AJA + DeckLink today).
 *
 * Per-vendor enumerators; makeDevice/the widget dispatch on
 * VideoInputSettings::vendor. The device picks the GPU-direct or CPU-staging
 * path per vendor (AJA supports both; DeckLink is host-staged today).
 */
class VideoInputProtocolFactory final : public Device::ProtocolFactory
{
  SCORE_CONCRETE("b3f0a91c-7d24-4e6b-8a3f-1c5e9d2074af")

public:
  QString prettyName() const noexcept override;
  Device::SyncDirections
  syncDirections(const Device::DeviceSettings& settings) const noexcept override;
  QString category() const noexcept override;
  QUrl manual() const noexcept override;

  Device::DeviceEnumerators
  getEnumerators(const score::DocumentContext& ctx) const override;

  Device::DeviceInterface* makeDevice(
      const Device::DeviceSettings& settings,
      const Explorer::DeviceDocumentPlugin& doc,
      const score::DocumentContext& ctx) override;

  const Device::DeviceSettings& defaultSettings() const noexcept override;

  Device::ProtocolSettingsWidget* makeSettingsWidget() override;

  Device::AddressDialog* makeAddAddressDialog(
      const Device::DeviceInterface& dev, const score::DocumentContext& ctx,
      QWidget* parent) override;
  Device::AddressDialog* makeEditAddressDialog(
      const Device::AddressSettings&, const Device::DeviceInterface& dev,
      const score::DocumentContext& ctx, QWidget*) override;

  QVariant
  makeProtocolSpecificSettings(const VisitorVariant& visitor) const override;

  void serializeProtocolSpecificSettings(
      const QVariant& data, const VisitorVariant& visitor) const override;

  bool checkCompatibility(
      const Device::DeviceSettings& a,
      const Device::DeviceSettings& b) const noexcept override;
};

class VideoInputDevice final : public Gfx::GfxInputDevice
{
  W_OBJECT(VideoInputDevice)

public:
  using Gfx::GfxInputDevice::GfxInputDevice;
  ~VideoInputDevice();

  //! The timecode of the frames captured, from cards that carry it
  const std::shared_ptr<ossia::sync::frame_timecode_endpoint>& timecode() const noexcept
  {
    return m_timecode;
  }

private:
  void disconnect() override;
  bool reconnect() override;
  ossia::net::device_base* getDevice() const override { return m_dev.get(); }

  std::shared_ptr<ossia::sync::frame_timecode_endpoint> m_timecode
      = std::make_shared<ossia::sync::frame_timecode_endpoint>();
  Gfx::video_texture_input_protocol* m_protocol{};
  mutable std::unique_ptr<ossia::net::device_base> m_dev;

  /// One per sensor, holding the control fd and the nodes under
  /// `<stream>/controls`. Kept here because they must outlive neither more nor
  /// less than the device they describe.
  // Held by unique_ptr to a type that only exists where V4L2 does, so it cannot
  // be declared unconditionally: destroying the vector needs the complete type,
  // and the defaulted destructor in the .cpp would be instantiated against a
  // forward declaration everywhere else. Reproduced by compiling this file with
  // SCORE_HAS_V4L2 undefined, which is what macOS and Windows do.
#if defined(SCORE_HAS_V4L2)
  mutable std::vector<std::unique_ptr<Gfx::V4L2::ControlTree>> m_controls;
#endif

  /// The score-side `/render/` group per stream: sensor corrections and
  /// viewport fitting, which no driver knows about. Not vendor-specific, so
  /// unlike the driver controls it exists on every platform.
  mutable std::vector<std::unique_ptr<Gfx::CaptureControlTree>> m_render;

  /// The Argus sensor controls, `<stream>/controls`. Argus-only: the V4L2 side
  /// gets the same group from the driver through V4L2::ControlTree. Guarded
  /// like m_controls is, since ArgusControlTree only exists where Argus does.
#if defined(SCORE_HAS_ARGUS)
  mutable std::vector<std::unique_ptr<Gfx::Argus::ArgusControlTree>> m_argusControls;
#endif
};

class VideoInputSettingsWidget final : public Device::ProtocolSettingsWidget
{
public:
  VideoInputSettingsWidget(QWidget* parent = nullptr);

  Device::DeviceSettings getSettings() const override;
  void setSettings(const Device::DeviceSettings& settings) override;

private:
  Vendor currentVendor() const;
  void onVendorChanged();
  void refreshDeviceList();
  void updateFormatList();

  /// Rebuild the rig checkboxes for the vendor and primary device in force.
  /// @p adoptShownState takes the current tick state as the selection first,
  /// which is right for a vendor or device change and wrong for setSettings --
  /// there the document's own list is the one to keep.
  void refreshRigList(bool adoptShownState = true);
  /// Tokens the user has picked, whether or not the device is plugged in now.
  QStringList selectedRigMembers() const;

  QFormLayout* m_layout{};
  QLineEdit* m_deviceNameEdit{};

  /// One checkbox per other camera of the same vendor. A rig shares a driver
  /// and a clock, so the candidates are never cross-vendor -- an AJA card and
  /// a V4L2 camera have nothing to synchronise through.
  QWidget* m_rigWidget{};
  QVBoxLayout* m_rigLayout{};
  std::vector<QCheckBox*> m_rigChecks;
  /// Carried across a rebuild so a saved rig survives being opened on a
  /// machine where one of its cameras is absent.
  QStringList m_rigSelection;
  /// Which vendor's namespace those tokens belong to. Kept because they are not
  /// portable between vendors, and a stale one must be dropped rather than
  /// shown as a member that happens not to be plugged in.
  Vendor m_rigSelectionVendor{Vendor::AJA};
  QComboBox* m_vendorCombo{};
  QComboBox* m_deviceCombo{};
  QComboBox* m_channelCombo{};
  QComboBox* m_formatCombo{};
  QComboBox* m_pixelFormatCombo{};
  QComboBox* m_resolutionModeCombo{};
  QComboBox* m_routingModeCombo{};
  QCheckBox* m_rdmaCheckbox{};
};

} // namespace Gfx::VideoIO
