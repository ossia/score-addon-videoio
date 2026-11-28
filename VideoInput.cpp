#include "VideoInput.hpp"

#if defined(SCORE_HAS_V4L2)
#include <linux/videodev2.h>
#endif

#include <Gfx/GfxApplicationPlugin.hpp>
#include <Gfx/GfxParameter.hpp>

#include <Video/ExternalInput.hpp>

#include <score/serialization/MimeVisitor.hpp>

#include <VideoIOCaps.hpp>

#include <ossia/network/generic/generic_device.hpp>

#include <QCheckBox>
#include <QRegularExpression>
#include <QVBoxLayout>
#include <QComboBox>

#include <algorithm>
#include <QDebug>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>

#include <wobjectimpl.h>

#include <memory>

#if defined(SCORE_HAS_AJA)
#include <AJA/AJAInput.hpp>
#include <AJA/AJAInputNode.hpp>

#include <ntv2card.h>
#include <ntv2devicescanner.h>
#endif

#if defined(SCORE_HAS_DECKLINK)
#include <decklink/DeckLinkCaptureNode.hpp>
#include <decklink/DeckLinkDevices.hpp>
#include <decklink/DeckLinkModeMap.hpp>
#endif

#if defined(SCORE_HAS_DELTACAST)
#include <deltacast/DeltacastCaptureNode.hpp>
#include <deltacast/DeltacastDevices.hpp>
#include <deltacast/DeltacastFormats.hpp>
#endif

#if defined(SCORE_HAS_BLUEFISH)
#include <bluefish/BluefishCaptureNode.hpp>
#include <bluefish/BluefishDevices.hpp>
#include <bluefish/BluefishSettings.hpp>
#endif

// Unconditional: m_render holds these on every platform, and ~VideoInputDevice
// is defined here. Behind a vendor guard, the defaulted destructor would be
// instantiated against a forward declaration everywhere that vendor is absent.
#include <Gfx/CaptureControlTree.hpp>

#if defined(SCORE_HAS_V4L2)
#include <v4l2/V4L2CaptureNode.hpp>
#include <v4l2/V4L2ControlTree.hpp>
#include <v4l2/V4L2Session.hpp>
#endif

#if defined(SCORE_HAS_ARGUS)
#include <argus/ArgusCaptureNode.hpp>
#include <argus/ArgusControlTree.hpp>
#include <argus/ArgusRuntime.hpp>
#endif

#if defined(SCORE_HAS_MAGEWELL)
#include <magewell/MagewellCaptureNode.hpp>
#include <magewell/MagewellDevices.hpp>
#include <magewell/MagewellFormats.hpp>
#endif

W_OBJECT_IMPL(Gfx::VideoIO::VideoInputDevice)

namespace Gfx::VideoIO
{
namespace
{

#if defined(SCORE_HAS_AJA)
Gfx::AJA::AJAInputPixelFormat ajaInputPixel(const QString& p) noexcept
{
  if(p == "YCbCr10") return Gfx::AJA::AJAInputPixelFormat::YCbCr10;
  if(p == "ARGB")    return Gfx::AJA::AJAInputPixelFormat::ARGB;
  if(p == "RGBA")    return Gfx::AJA::AJAInputPixelFormat::RGBA;
  return Gfx::AJA::AJAInputPixelFormat::YCbCr8;
}

Gfx::AJA::AJAInputSettings toAjaInput(const VideoInputSettings& s)
{
  Gfx::AJA::AJAInputSettings a;
  a.deviceName = s.deviceName;
  a.deviceIndex = s.deviceIndex;
  a.channelIndex = s.channelIndex;
  a.videoFormat = s.videoFormat;
  a.pixelFormat = ajaInputPixel(s.pixelFormat);
  a.resolutionMode = static_cast<Gfx::AJA::AJAInputResolutionMode>(s.resolutionMode);
  a.routingMode = static_cast<Gfx::AJA::AJAInputRoutingMode>(s.routingMode);
  a.useRDMA = s.useRDMA;
  return a;
}
#endif

#if defined(SCORE_HAS_DECKLINK)
Gfx::DeckLink::DeckLinkInputSettings toDeckLinkInput(const VideoInputSettings& s)
{
  Gfx::DeckLink::DeckLinkInputSettings d;
  d.deviceIndex = s.deviceIndex;
  d.autoDetect = (s.videoFormat == "Auto");
  d.displayMode = Gfx::DeckLink::bmdModeFromToken(s.videoFormat);
  d.pixelFormat = Gfx::DeckLink::bmdPixelFromToken(s.pixelFormat);
  return d;
}
#endif

#if defined(SCORE_HAS_DELTACAST)
Gfx::Deltacast::DeltacastInputSettings toDeltacastInput(const VideoInputSettings& s)
{
  Gfx::Deltacast::DeltacastInputSettings d;
  d.deviceIndex = s.deviceIndex;
  // 0 = auto-detect the incoming standard (the RX signal drives the geometry);
  // the widget's "expected format" is only a UI hint for capture.
  d.videoStandard = 0;
  d.bufferPacking = Gfx::Deltacast::vhdPackingFromToken(s.pixelFormat);
  d.useRDMA = s.useRDMA; // user-visible switch to force the host-staged path
  return d;
}
#endif

#if defined(SCORE_HAS_BLUEFISH)
Gfx::Bluefish::BluefishInputSettings toBluefishInput(const VideoInputSettings& s)
{
  Gfx::Bluefish::BluefishInputSettings b;
  b.deviceIndex = std::max(1, s.deviceIndex); // Bluefish ids are 1-based
  // The incoming video mode is auto-detected (bfcUtilsGetRecommendedSetupInfoInput);
  // the widget's "expected format" is only a UI hint.
  b.memoryFormat = Gfx::Bluefish::memFmtFromToken(s.pixelFormat);
  return b;
}
#endif

#if defined(SCORE_HAS_MAGEWELL)
Gfx::Magewell::MagewellInputSettings toMagewellInput(const VideoInputSettings& s)
{
  Gfx::Magewell::MagewellInputSettings m;
  m.deviceIndex = s.deviceIndex;
  // Magewell auto-detects the incoming signal (geometry comes from
  // MWGetVideoSignalStatus), so videoFormat is ignored; only the FOURCC matters.
  m.fourcc = Gfx::Magewell::fourccFromToken(s.pixelFormat);
  return m;
}
#endif

} // namespace

// =============================================================================
// VideoInputProtocolFactory
// =============================================================================

Device::SyncDirections
VideoInputProtocolFactory::syncDirections(const Device::DeviceSettings& settings) const noexcept
{
  const auto s = settings.deviceSpecificSettings.value<VideoInputSettings>();
  return {.receive = s.vendor == Vendor::AJA, .send = false};
}

QString VideoInputProtocolFactory::prettyName() const noexcept
{
  return QObject::tr("Direct Video Input");
}

QString VideoInputProtocolFactory::category() const noexcept
{
  return StandardCategories::video_in;
}

QUrl VideoInputProtocolFactory::manual() const noexcept
{
  return QUrl("https://ossia.io/score-docs/devices/aja-device.html");
}

Device::DeviceInterface* VideoInputProtocolFactory::makeDevice(
    const Device::DeviceSettings& settings, const Explorer::DeviceDocumentPlugin&,
    const score::DocumentContext& ctx)
{
  return new VideoInputDevice{settings, ctx};
}

const Device::DeviceSettings&
VideoInputProtocolFactory::defaultSettings() const noexcept
{
  static Device::DeviceSettings settings;
  if(settings.name.isEmpty())
  {
    settings.name = "Direct Video In";
    VideoInputSettings set;
    set.deviceName = "Direct Video In";
    settings.deviceSpecificSettings = QVariant::fromValue(set);
  }
  return settings;
}

Device::ProtocolSettingsWidget* VideoInputProtocolFactory::makeSettingsWidget()
{
  return new VideoInputSettingsWidget;
}

Device::AddressDialog* VideoInputProtocolFactory::makeAddAddressDialog(
    const Device::DeviceInterface&, const score::DocumentContext&, QWidget*)
{
  return nullptr;
}

Device::AddressDialog* VideoInputProtocolFactory::makeEditAddressDialog(
    const Device::AddressSettings&, const Device::DeviceInterface&,
    const score::DocumentContext&, QWidget*)
{
  return nullptr;
}

QVariant VideoInputProtocolFactory::makeProtocolSpecificSettings(
    const VisitorVariant& visitor) const
{
  return makeProtocolSpecificSettings_T<VideoInputSettings>(visitor);
}

void VideoInputProtocolFactory::serializeProtocolSpecificSettings(
    const QVariant& data, const VisitorVariant& visitor) const
{
  serializeProtocolSpecificSettings_T<VideoInputSettings>(data, visitor);
}

bool VideoInputProtocolFactory::checkCompatibility(
    const Device::DeviceSettings& a, const Device::DeviceSettings& b) const noexcept
{
  // "Can a and b coexist?" — the device explorer also probes against an empty
  // DeviceSettings{} (null protocol), which must always be compatible.
  if(a.protocol != b.protocol)
    return true;
  auto sa = a.deviceSpecificSettings.value<VideoInputSettings>();
  auto sb = b.deviceSpecificSettings.value<VideoInputSettings>();
  // Only one input device may own a given physical card at a time (the
  // backends acquire the whole board, e.g. AcquireStreamForApplication).
  return !(sa.vendor == sb.vendor && sa.deviceIndex == sb.deviceIndex);
}

// =============================================================================
// VideoInputDevice
// =============================================================================

VideoInputDevice::~VideoInputDevice() = default;

void VideoInputDevice::disconnect()
{
  Gfx::GfxInputDevice::disconnect();
  // Before the device: a control tree holds parameters owned by the device's
  // nodes and a socket notifier that can fire at any time, so outliving the
  // device by even one event means pushing into freed memory.
#if defined(SCORE_HAS_V4L2)
  m_controls.clear();
#endif
  m_render.clear();
#if defined(SCORE_HAS_ARGUS)
  m_argusControls.clear();
#endif
  auto prev = std::move(m_dev);
  m_dev = {};
  deviceChanged(prev.get(), nullptr);
}

bool VideoInputDevice::reconnect()
{
  disconnect();

  try
  {
    auto set = settings().deviceSpecificSettings.value<VideoInputSettings>();
    auto plug = m_ctx.findPlugin<Gfx::DocumentPlugin>();
    if(!plug)
      return connected();

    // GPU-direct path: vendor node + simple_texture_input_device (the Spout/
    // Syphon plumbing for a foreign-owned QRhi texture).
    auto registerGpuDirect = [&](score::gfx::Node* node) {
      m_dev = std::make_unique<Gfx::simple_texture_input_device>(
          node, &plug->exec,
          std::make_unique<Gfx::simple_texture_input_protocol>(),
          settings().name.toStdString());
      m_protocol = nullptr;
      deviceChanged(nullptr, m_dev.get());
    };

    switch(set.vendor)
    {
      case Vendor::AJA:
      {
#if defined(SCORE_HAS_AJA)
        if(set.useRDMA)
        {
          auto aja = toAjaInput(set);
          aja.timecode = m_timecode;
          registerGpuDirect(new Gfx::AJA::AJAInputNode{aja});
          qDebug() << "Direct Video Input: AJA GPU-direct node";
          return connected();
        }
        // CPU-staging fallback: AJA -> AVFrame -> GPUVideoDecoder upload.
        if(set.pixelFormat == "YCbCr10")
        {
          qWarning() << "Direct Video Input: v210 (10-bit YCbCr) needs the "
                        "GPU-direct path; enable RDMA or pick another format.";
          return false;
        }
        auto aja = toAjaInput(set);
        aja.timecode = m_timecode;
        auto dec = Gfx::AJA::makeAJACapture(aja);
        if(!dec)
        {
          qWarning() << "Direct Video Input: AJA open() failed";
          return false;
        }
        m_protocol
            = new Gfx::video_texture_input_protocol{std::move(dec), plug->exec};
        m_dev = std::make_unique<Gfx::video_texture_input_device>(
            std::unique_ptr<ossia::net::protocol_base>(m_protocol),
            settings().name.toStdString());
        deviceChanged(nullptr, m_dev.get());
        qDebug() << "Direct Video Input: AJA CPU-staging path";
#else
        qDebug() << "Direct Video Input: AJA not compiled in";
        return false;
#endif
        break;
      }
      case Vendor::DeckLink:
      {
#if defined(SCORE_HAS_DECKLINK)
        registerGpuDirect(new Gfx::DeckLink::DeckLinkCaptureNode{toDeckLinkInput(set)});
        qDebug() << "Direct Video Input: DeckLink host-staged node";
        return connected();
#else
        qDebug() << "Direct Video Input: DeckLink not compiled in";
        return false;
#endif
        break;
      }
      case Vendor::Deltacast:
      {
#if defined(SCORE_HAS_DELTACAST)
        registerGpuDirect(
            new Gfx::Deltacast::DeltacastCaptureNode{toDeltacastInput(set)});
        qDebug() << "Direct Video Input: DELTACAST host-staged node";
        return connected();
#else
        qDebug() << "Direct Video Input: DELTACAST not compiled in";
        return false;
#endif
        break;
      }
      case Vendor::Bluefish:
      {
#if defined(SCORE_HAS_BLUEFISH)
        registerGpuDirect(
            new Gfx::Bluefish::BluefishCaptureNode{toBluefishInput(set)});
        qDebug() << "Direct Video Input: Bluefish444 host-staged node";
        return connected();
#else
        qDebug() << "Direct Video Input: Bluefish444 not compiled in";
        return false;
#endif
        break;
      }
      case Vendor::V4L2:
      {
#if defined(SCORE_HAS_V4L2)
        Gfx::V4L2::V4L2InputSettings v4l2;
        // devicePath is the node; deviceName is what the user called this
        // device in score and has never been a path. Opening the latter meant
        // open("vi-output, imx676 9-001a (/dev/video0)") -> ENOENT, and the
        // capture silently never started.
        v4l2.device = set.devicePath.isEmpty()
                          ? ("/dev/video" + std::to_string(set.deviceIndex))
                          : set.devicePath.toStdString();

        // Geometry and pixel format were being dropped here, so the node always
        // took whatever the device happened to be configured for and the two
        // settings fields did nothing on this vendor. A left-empty field still
        // means "keep the driver's current setting" -- V4L2Session only writes
        // the members that are non-zero.
        //
        // VideoFormat is a "<width>x<height>" string for V4L2 (the SDI vendors'
        // mode names have no meaning for a webcam), and PixelFormat is a fourcc
        // spelled out, e.g. "NV12".
        if(const auto geom = set.videoFormat.split('x'); geom.size() == 2)
        {
          bool okW = false, okH = false;
          const auto w = geom[0].trimmed().toUInt(&okW);
          const auto h = geom[1].trimmed().toUInt(&okH);
          if(okW && okH)
          {
            v4l2.width = w;
            v4l2.height = h;
          }
        }
        if(const auto pf = set.pixelFormat.trimmed().toLatin1(); pf.size() == 4)
        {
          v4l2.fourcc = v4l2_fourcc(
              std::uint8_t(pf[0]), std::uint8_t(pf[1]), std::uint8_t(pf[2]),
              std::uint8_t(pf[3]));
        }
        if(!set.rigPaths.trimmed().isEmpty())
        {
          // A rig: one device, one child per sensor, all sharing a correlator
          // so their renderers are handed frames from the same capture. The
          // rig is named after the device, so two rigs in one document stay
          // separate; the member index is the child's position, which is why
          // it is not a user-facing setting.
          QStringList paths{QString::fromStdString(v4l2.device)};
          for(const auto& extra : set.rigPaths.split(',', Qt::SkipEmptyParts))
            if(const auto t = extra.trimmed(); !t.isEmpty())
              paths.push_back(t);

          auto dev = std::make_unique<Gfx::multi_texture_input_device>(
              std::make_unique<Gfx::simple_texture_input_protocol>(),
              settings().name.toStdString());

          for(int i = 0; i < paths.size(); ++i)
          {
            auto member = v4l2;
            member.device = paths[i].trimmed().toStdString();
            member.syncRig = settings().name.toStdString();
            member.syncMember = std::size_t(i);
            member.syncMembers = std::size_t(paths.size());

            auto* node = new Gfx::V4L2::V4L2CaptureNode{member};
            auto* streamNode = dev->add_stream(
                node, &plug->exec, QString("cam%1").arg(i).toStdString());

            // Each sensor carries its own controls: on a rig the two are
            // separate devices with separate exposures, and a single shared
            // group would silently drive only one of them.
            if(streamNode)
            {
              auto ctl = std::make_unique<Gfx::V4L2::ControlTree>(
                  member.device, *dev, *streamNode);
              if(ctl->valid())
              {
                m_controls.push_back(std::move(ctl));
              }
              else
              {
                // The rig still streams -- controls are not needed to capture --
                // but one member ends up with a /controls/ group and the other
                // without, which looks like a bug in the tree rather than a
                // sensor that would not open. A wedged sensor answers
                // VIDIOC_STREAMON and every control ioctl with -EREMOTEIO.
                qWarning() << "Direct Video Input: no controls for"
                           << QString::fromStdString(member.device) << "(cam"
                           << int(i) << ") -- it streams, but its exposure, gain"
                           << "and frame_rate are not settable from score";
              }

              // Declared by us, next to the driver's own: the demosaic
              // corrections and how the frame is fitted.
              m_render.push_back(std::make_unique<Gfx::CaptureControlTree>(
                  node->adjustments(), *dev, *streamNode));
            }
          }

          {
            auto& root = dev->get_root_node();
            QStringList kids;
            for(const auto& c : root.children_copy())
              kids.push_back(QString::fromStdString(c->get_name()));
            qDebug() << "Direct Video Input: V4L2 rig of" << paths.size()
                     << "sensors:" << paths << "-> children:" << kids;
          }

          m_dev = std::move(dev);
          m_protocol = nullptr;
          deviceChanged(nullptr, m_dev.get());
          return connected();
        }

        auto* v4l2Node = new Gfx::V4L2::V4L2CaptureNode{v4l2};
        registerGpuDirect(v4l2Node);
        if(m_dev)
        {
          m_render.push_back(std::make_unique<Gfx::CaptureControlTree>(
              v4l2Node->adjustments(), *m_dev, m_dev->get_root_node()));
          auto ctl = std::make_unique<Gfx::V4L2::ControlTree>(
              v4l2.device, *m_dev, m_dev->get_root_node());
          if(ctl->valid())
          {
            qDebug() << "Direct Video Input: V4L2" << ctl->count()
                     << "controls exposed";
            m_controls.push_back(std::move(ctl));
          }
          else
          {
            qWarning() << "Direct Video Input: no controls for"
                       << QString::fromStdString(v4l2.device)
                       << "-- it streams, but its exposure, gain and frame_rate"
                       << "are not settable from score";
          }
        }
        qDebug() << "Direct Video Input: V4L2 host-staged node";
        return connected();
#else
        qDebug() << "Direct Video Input: V4L2 not compiled in";
        return false;
#endif
        break;
      }
      case Vendor::Argus:
      {
#if defined(SCORE_HAS_ARGUS)
        Gfx::Argus::ArgusSettings a;
        a.sensorId = std::uint32_t(std::max(0, set.deviceIndex));
        // sensorMode -1 = "best match", the same default the GStreamer element
        // uses; ResolutionMode carries it so no new settings field is needed.
        a.sensorMode = set.resolutionMode > 0 ? (set.resolutionMode - 1) : -1;
        if(const auto geom = set.videoFormat.split('x'); geom.size() == 2)
        {
          bool okW = false, okH = false;
          const auto w = geom[0].trimmed().toUInt(&okW);
          const auto h = geom[1].trimmed().toUInt(&okH);
          if(okW && okH)
          {
            a.width = w;
            a.height = h;
          }
        }
        // A rig: `rigPaths` names the other sensors of the same head. An Argus
        // sensor is an index into the camera provider rather than a device
        // node, so the field is read as a comma-separated id list with
        // `deviceIndex` as member 0 -- the same "the rest of the rig" meaning
        // it has for V4L2, spelled the way this vendor addresses a sensor.
        std::vector<std::uint32_t> ids{a.sensorId};
        for(const auto& extra : set.rigPaths.split(',', Qt::SkipEmptyParts))
        {
          bool ok = false;
          const auto id = extra.trimmed().toUInt(&ok);
          if(ok && std::find(ids.begin(), ids.end(), id) == ids.end())
            ids.push_back(id);
          else if(!ok)
            qWarning() << "Direct Video Input: Argus rig member" << extra
                       << "is not a sensor id; ignored";
        }

        if(ids.size() > 1)
        {
          // Unlike V4L2, the members do not merely share a correlator: they
          // share the capture session itself where the driver allows it, which
          // is what puts both eyes on one exposure and one clock.
          a.sensorIds = ids;
          a.syncRig = settings().name.toStdString();

          auto dev = std::make_unique<Gfx::multi_texture_input_device>(
              std::make_unique<Gfx::simple_texture_input_protocol>(),
              settings().name.toStdString());

          for(std::size_t i = 0; i < ids.size(); ++i)
          {
            auto member = a;
            member.sensorId = ids[i];
            member.syncMember = i;

            auto* node = new Gfx::Argus::ArgusCaptureNode{member};
            auto* streamNode = dev->add_stream(
                node, &plug->exec, QString("cam%1").arg(int(i)).toStdString());
            if(streamNode)
            {
              m_render.push_back(std::make_unique<Gfx::CaptureControlTree>(
                  node->adjustments(), *dev, *streamNode));

              // Argus publishes no controls to walk, unlike V4L2: the knobs are
              // setters on a Request, so the group is written out rather than
              // discovered. Without this a rig shows only /render/, and the
              // sensor's own exposure is unreachable from score.
              auto live = node->live;
              m_argusControls.push_back(std::make_unique<Gfx::Argus::ArgusControlTree>(
                  member, [live](const Gfx::Argus::ArgusSettings& s) {
                return live->apply(s);
                  }, *dev, *streamNode));
            }
          }

          qDebug() << "Direct Video Input: Argus rig of" << int(ids.size())
                   << "sensors:" << set.deviceIndex << "+" << set.rigPaths;

          m_dev = std::move(dev);
          m_protocol = nullptr;
          deviceChanged(nullptr, m_dev.get());
          return connected();
        }

        auto* argusNode = new Gfx::Argus::ArgusCaptureNode{a};
        registerGpuDirect(argusNode);
        if(m_dev)
        {
          m_render.push_back(std::make_unique<Gfx::CaptureControlTree>(
              argusNode->adjustments(), *m_dev, m_dev->get_root_node()));
          auto live = argusNode->live;
          m_argusControls.push_back(std::make_unique<Gfx::Argus::ArgusControlTree>(
              a, [live](const Gfx::Argus::ArgusSettings& s) { return live->apply(s); },
              *m_dev, m_dev->get_root_node()));
        }
        qDebug() << "Direct Video Input: Argus camera node";
        return connected();
#else
        qDebug() << "Direct Video Input: Argus not compiled in";
        return false;
#endif
      }
      case Vendor::Magewell:
      {
#if defined(SCORE_HAS_MAGEWELL)
        registerGpuDirect(
            new Gfx::Magewell::MagewellCaptureNode{toMagewellInput(set)});
        qDebug() << "Direct Video Input: Magewell host-staged node";
        return connected();
#else
        qDebug() << "Direct Video Input: Magewell not compiled in";
        return false;
#endif
        break;
      }
    }
  }
  catch(std::exception& e)
  {
    qDebug() << "Direct Video Input: reconnect failed:" << e.what();
  }
  catch(...)
  {
  }
  return connected();
}

// =============================================================================
// VideoInputSettingsWidget
// =============================================================================

VideoInputSettingsWidget::VideoInputSettingsWidget(QWidget* parent)
    : Device::ProtocolSettingsWidget{parent}
{
  m_layout = new QFormLayout{this};

  m_deviceNameEdit = new QLineEdit{this};
  m_deviceNameEdit->setText("Direct Video In");
  m_layout->addRow(tr("Name"), m_deviceNameEdit);
  this->checkForChanges(m_deviceNameEdit);

  m_vendorCombo = new QComboBox{this};
#if defined(SCORE_HAS_AJA)
  m_vendorCombo->addItem("AJA", static_cast<int>(Vendor::AJA));
#endif
#if defined(SCORE_HAS_DECKLINK)
  m_vendorCombo->addItem("Blackmagic DeckLink", static_cast<int>(Vendor::DeckLink));
#endif
#if defined(SCORE_HAS_DELTACAST)
  m_vendorCombo->addItem("DELTACAST", static_cast<int>(Vendor::Deltacast));
#endif
#if defined(SCORE_HAS_BLUEFISH)
  m_vendorCombo->addItem("Bluefish444", static_cast<int>(Vendor::Bluefish));
#endif
#if defined(SCORE_HAS_V4L2)
  m_vendorCombo->addItem("V4L2 (Linux)", static_cast<int>(Vendor::V4L2));
#endif
#if defined(SCORE_HAS_MAGEWELL)
  m_vendorCombo->addItem("Magewell", static_cast<int>(Vendor::Magewell));
#endif
#if defined(SCORE_HAS_ARGUS)
  // Only where a provider actually answers: on a Tegra with the daemon down
  // every Argus device would fail to open, and offering the vendor anyway
  // sends the user hunting a configuration problem in score.
  if(Gfx::Argus::argusAvailable())
    m_vendorCombo->addItem("NVIDIA Argus (Tegra ISP)", static_cast<int>(Vendor::Argus));
#endif
  m_layout->addRow(tr("Vendor"), m_vendorCombo);

  m_deviceCombo = new QComboBox{this};
  m_layout->addRow(tr("Device"), m_deviceCombo);

  // The other cameras this one is frame-locked to. A list of checkboxes rather
  // than a text field because the only valid entries are devices that exist,
  // of this same vendor -- which the widget knows and the user should not have
  // to spell.
  m_rigWidget = new QWidget{this};
  m_rigLayout = new QVBoxLayout{m_rigWidget};
  m_rigLayout->setContentsMargins(0, 0, 0, 0);
  m_layout->addRow(tr("Frame-locked with"), m_rigWidget);

  m_channelCombo = new QComboBox{this};
  for(int i = 1; i <= 8; ++i)
    m_channelCombo->addItem(QString("Channel %1").arg(i), i - 1);
  m_layout->addRow(tr("Channel"), m_channelCombo);

  m_formatCombo = new QComboBox{this};
  m_layout->addRow(tr("Expected format"), m_formatCombo);

  m_pixelFormatCombo = new QComboBox{this};
  m_layout->addRow(tr("Pixel format"), m_pixelFormatCombo);

  m_resolutionModeCombo = new QComboBox{this};
  m_resolutionModeCombo->addItem(tr("Auto (single-link / 4K / 8K detected)"), 0);
  m_resolutionModeCombo->addItem(tr("Single-link (1080p / 4K via 12G)"), 1);
  m_resolutionModeCombo->addItem(tr("Quad-link 4K (4 SDI inputs)"), 2);
  m_resolutionModeCombo->addItem(tr("Quad-link 8K (4 SDI inputs)"), 3);
  m_layout->addRow(tr("Resolution mode"), m_resolutionModeCombo);

  m_routingModeCombo = new QComboBox{this};
  m_routingModeCombo->addItem(tr("SQD — Square Division"), 0);
  m_routingModeCombo->addItem(tr("TSI — Two-Sample Interleave"), 1);
  m_layout->addRow(tr("Quad routing"), m_routingModeCombo);

  m_rdmaCheckbox = new QCheckBox{tr("GPU-direct (RDMA / DVP) when available"), this};
  m_rdmaCheckbox->setChecked(true);
  m_layout->addRow(m_rdmaCheckbox);

  connect(
      m_vendorCombo, qOverload<int>(&QComboBox::currentIndexChanged), this,
      [this](int) { onVendorChanged(); });
  connect(
      m_deviceCombo, qOverload<int>(&QComboBox::currentIndexChanged), this,
      [this](int) {
        updateFormatList();
        refreshRigList();
      });

  onVendorChanged();
}

/// Whether a rig -- several sensors driven as one frame-locked capture -- is
/// even a notion for this vendor. Defined below, next to the list it gates.
static bool vendorSupportsRig(Vendor v) noexcept;

Vendor VideoInputSettingsWidget::currentVendor() const
{
  return static_cast<Vendor>(m_vendorCombo->currentData().toInt());
}

void VideoInputSettingsWidget::onVendorChanged()
{
  const bool isAja = currentVendor() == Vendor::AJA;

  auto setRow = [this](QWidget* w, bool vis) {
    if(auto* l = m_layout->labelForField(w))
      l->setVisible(vis);
    w->setVisible(vis);
  };
  setRow(m_resolutionModeCombo, isAja);
  setRow(m_routingModeCombo, isAja);
  // Only AJA plumbs channelIndex through to its backend; on the other vendors
  // the selector would silently do nothing (their input settings carry no
  // channel), so hide it like the output widget does.
  setRow(m_channelCombo, isAja);
  // GPU-direct capture exists for AJA (RDMA/DVP) and Deltacast (RDMA).
  m_rdmaCheckbox->setVisible(isAja || currentVendor() == Vendor::Deltacast);

  const bool isMagewell = currentVendor() == Vendor::Magewell;

  m_pixelFormatCombo->clear();
  if(isAja)
  {
    m_pixelFormatCombo->addItem("YCbCr 8-bit (UYVY)", "YCbCr8");
    m_pixelFormatCombo->addItem("YCbCr 10-bit (v210, GPU-direct only)", "YCbCr10");
    m_pixelFormatCombo->addItem("ARGB (32-bit BGRA)", "ARGB");
    m_pixelFormatCombo->addItem("RGBA (32-bit RGBA)", "RGBA");
  }
  else if(isMagewell)
  {
    // Magewell FOURCC tokens (translated to MWFOURCC_* in toMagewellInput).
    m_pixelFormatCombo->addItem("YCbCr 8-bit (UYVY)", "UYVY");
    m_pixelFormatCombo->addItem("YCbCr 10-bit (v210)", "V210");
    m_pixelFormatCombo->addItem("BGRA 8-bit", "BGRA");
    m_pixelFormatCombo->addItem("RGBA 8-bit", "RGBA");
  }
#if defined(SCORE_HAS_V4L2)
  else if(currentVendor() == Vendor::V4L2)
  {
    // The node's own fourccs. The consumer takes a literal four-character code,
    // so the SDI tokens below ("YCbCr8" and friends) are the wrong length and
    // were silently discarded, leaving whatever the driver was set to.
    m_pixelFormatCombo->addItem(tr("Auto"), QString{});
    const auto path = m_deviceCombo->currentData().toString().toStdString();
    std::vector<QString> seen;
    for(const auto& m : Gfx::V4L2::enumerateModes(path))
    {
      const char cc[5]
          = {char(m.fourcc & 0xff), char((m.fourcc >> 8) & 0xff),
             char((m.fourcc >> 16) & 0xff), char((m.fourcc >> 24) & 0xff), 0};
      const auto tok = QString::fromLatin1(cc);
      if(tok.size() != 4 || std::find(seen.begin(), seen.end(), tok) != seen.end())
        continue;
      // Only what the wire unpackers can actually turn into a texture. A BRIO
      // offers MJPG, and this path has no JPEG decoder: offering it means the
      // one thing a user is invited to pick is the one that renders nothing.
      // The driver name only remaps one known layout onto another, never
      // Unknown onto known, so decodability does not depend on it.
      if(Gfx::V4L2::neutralFromV4L2Fourcc(m.fourcc, {})
         == Video::VideoPixelFormat::Unknown)
        continue;
      seen.push_back(tok);
      m_pixelFormatCombo->addItem(tok, tok);
    }
  }
#endif
  else
  {
    m_pixelFormatCombo->addItem("YCbCr 8-bit", "YCbCr8");
    m_pixelFormatCombo->addItem("YCbCr 10-bit", "YCbCr10");
    m_pixelFormatCombo->addItem("BGRA 8-bit", "RGB8");
    // "RGB 10-bit" only exists in the DeckLink map; on Deltacast/Bluefish it
    // would silently degrade to 8-bit YCbCr.
    if(currentVendor() == Vendor::DeckLink)
      m_pixelFormatCombo->addItem("RGB 10-bit", "RGB10");
  }

  refreshDeviceList();
  updateFormatList();
  refreshRigList();
}

void VideoInputSettingsWidget::refreshDeviceList()
{
  m_deviceCombo->clear();
  const Vendor vendor = currentVendor();
  if(vendor == Vendor::AJA)
  {
#if defined(SCORE_HAS_AJA)
    CNTV2DeviceScanner scanner;
    for(unsigned i = 0; i < scanner.GetNumDevices(); ++i)
    {
      NTV2DeviceInfo info;
      if(scanner.GetDeviceInfo(i, info))
        m_deviceCombo->addItem(
            QString::fromStdString(info.deviceIdentifier), static_cast<int>(i));
    }
#endif
  }
#if defined(SCORE_HAS_DECKLINK)
  else if(vendor == Vendor::DeckLink)
  {
    Gfx::DeckLink::ensureComInit();
    for(const auto& dev : Gfx::DeckLink::enumerateDevices())
      if(dev.canInput)
        m_deviceCombo->addItem(
            QString::fromStdString(dev.displayName), dev.index);
  }
#endif
#if defined(SCORE_HAS_DELTACAST)
  else if(vendor == Vendor::Deltacast)
  {
    Gfx::Deltacast::ensureVhdInit();
    for(const auto& dev : Gfx::Deltacast::enumerateDevices())
      if(dev.canInput)
        m_deviceCombo->addItem(
            QString::fromStdString(dev.displayName), dev.index);
  }
#endif
#if defined(SCORE_HAS_V4L2)
  else if(vendor == Vendor::V4L2)
  {
    // The node path is the identity here, not an index: a single USB camera
    // exposes several /dev/videoN and only some of them capture.
    for(const auto& dev : Gfx::V4L2::enumerateDevices())
      if(dev.canCapture)
        m_deviceCombo->addItem(
            QString::fromStdString(dev.card + " (" + dev.path + ")"),
            QString::fromStdString(dev.path));
  }
#endif
#if defined(SCORE_HAS_BLUEFISH)
  else if(vendor == Vendor::Bluefish)
  {
    Gfx::Bluefish::ensureBlueInit();
    for(const auto& dev : Gfx::Bluefish::enumerateDevices())
      if(dev.canInput)
        m_deviceCombo->addItem(
            QString::fromStdString(dev.displayName), dev.index);
  }
#endif
#if defined(SCORE_HAS_MAGEWELL)
  else if(vendor == Vendor::Magewell)
  {
    Gfx::Magewell::ensureMwInit();
    for(const auto& dev : Gfx::Magewell::enumerateDevices())
      if(dev.canInput)
        m_deviceCombo->addItem(
            QString::fromStdString(dev.displayName), dev.index);
  }
#endif
#if defined(SCORE_HAS_ARGUS)
  else if(vendor == Vendor::Argus)
  {
    // The provider's own index is the identity; there is no device node to
    // address a Tegra sensor by.
    for(const auto& cam : Gfx::Argus::argusCameras())
      m_deviceCombo->addItem(
          QString("%1 (sensor %2)")
              .arg(QString::fromStdString(cam.model))
              .arg(cam.index),
          int(cam.index));
  }
#endif
  if(m_deviceCombo->count() == 0)
    m_deviceCombo->addItem(tr("(no device detected)"), -1);
}

static bool vendorSupportsRig(Vendor v) noexcept
{
  // A rig means several sensors driven from one capture, so its members share a
  // driver and a clock. The SDI cards address several inputs through one board
  // rather than several devices, and nothing frame-locks a V4L2 camera to an
  // AJA card, so the notion only applies to these two.
  return v == Vendor::V4L2 || v == Vendor::Argus;
}

QStringList VideoInputSettingsWidget::selectedRigMembers() const
{
  QStringList out;
  for(auto* cb : m_rigChecks)
    if(cb->isChecked())
      out.push_back(cb->property("rigToken").toString());
  return out;
}

void VideoInputSettingsWidget::refreshRigList(bool adoptShownState)
{
  // Rebuilt on every vendor and device change, so by default what is ticked now
  // carries over -- the user may have just set it. setSettings passes false
  // because it has a selection from the document that must not be overwritten
  // by whatever the widget happened to be showing before.
  if(adoptShownState && !m_rigChecks.empty())
    m_rigSelection = selectedRigMembers();

  // A token only means anything inside its vendor's namespace: "1" is an Argus
  // sensor and a nonsense device path, "/dev/video1" the reverse. Carrying a
  // selection across a vendor change showed the old vendor's members as
  // "not detected" and left them ticked, so switching vendor and pressing Add
  // wrote the previous vendor's ids onto the new one.
  if(currentVendor() != m_rigSelectionVendor)
    m_rigSelection.clear();
  m_rigSelectionVendor = currentVendor();

  for(auto* cb : m_rigChecks)
  {
    m_rigLayout->removeWidget(cb);
    delete cb;
  }
  m_rigChecks.clear();

  const auto vendor = currentVendor();
  const bool rigCapable = vendorSupportsRig(vendor);
  if(auto* l = m_layout->labelForField(m_rigWidget))
    l->setVisible(rigCapable);
  m_rigWidget->setVisible(rigCapable);
  if(!rigCapable)
    return;

  // The primary device is member 0 of its own rig and must not be offered as a
  // partner to itself.
  // V4L2 stores the node path, Argus the sensor index; both render to the same
  // string the rig tokens use.
  const QString primary = m_deviceCombo->currentData().toString();

  QStringList offered;
  auto addCandidate = [&](const QString& label, const QString& token) {
    if(token.isEmpty() || token == primary)
      return;
    auto* cb = new QCheckBox{label, m_rigWidget};
    cb->setProperty("rigToken", token);
    cb->setChecked(m_rigSelection.contains(token));
    m_rigLayout->addWidget(cb);
    m_rigChecks.push_back(cb);
    offered.push_back(token);
    this->checkForChanges(cb);
  };

#if defined(SCORE_HAS_V4L2)
  if(vendor == Vendor::V4L2)
    for(const auto& dev : Gfx::V4L2::enumerateDevices())
      if(dev.canCapture)
        addCandidate(
            QString::fromStdString(dev.card + " (" + dev.path + ")"),
            QString::fromStdString(dev.path));
#endif
#if defined(SCORE_HAS_ARGUS)
  if(vendor == Vendor::Argus)
    for(const auto& cam : Gfx::Argus::argusCameras())
      addCandidate(
          QString("%1 (sensor %2)")
              .arg(QString::fromStdString(cam.model))
              .arg(cam.index),
          QString::number(cam.index));
#endif

  // A member that is configured but not plugged in stays on the list, ticked
  // and named. Dropping it would quietly rewrite the rig the next time the
  // document was saved on a machine with one camera unplugged.
  for(const auto& token : m_rigSelection)
  {
    if(token == primary || offered.contains(token))
      continue;
    auto* cb = new QCheckBox{tr("%1 (not detected)").arg(token), m_rigWidget};
    cb->setProperty("rigToken", token);
    cb->setChecked(true);
    m_rigLayout->addWidget(cb);
    m_rigChecks.push_back(cb);
    this->checkForChanges(cb);
  }

  if(m_rigChecks.empty())
  {
    auto* none = new QCheckBox{tr("(no other camera of this vendor)"), m_rigWidget};
    none->setEnabled(false);
    none->setProperty("rigToken", QString{});
    m_rigLayout->addWidget(none);
    m_rigChecks.push_back(none);
  }
}

void VideoInputSettingsWidget::updateFormatList()
{
  // Items carry the token as their text (getSettings reads currentText).
  const QString prev = m_formatCombo->currentText();
  m_formatCombo->clear();

  // V4L2 is not an SDI card: its modes are whatever the node advertises, and
  // the consumer parses "<width>x<height>". Offering the fixed SDI mode names
  // here meant nothing ever parsed and the geometry silently stayed at
  // whatever the driver was last left at -- which on the 12.6 MP sensors is
  // full resolution, far past what the host-staged rung can carry.
#if defined(SCORE_HAS_V4L2)
  if(currentVendor() == Vendor::V4L2)
  {
    const auto path = m_deviceCombo->currentData().toString().toStdString();
    std::vector<QString> seen;
    for(const auto& m : Gfx::V4L2::enumerateModes(path))
    {
      if(m.width == 0 || m.height == 0)
        continue;
      const auto tok = QStringLiteral("%1x%2").arg(m.width).arg(m.height);
      if(std::find(seen.begin(), seen.end(), tok) != seen.end())
        continue;
      seen.push_back(tok);
      m_formatCombo->addItem(tok);
    }
    // "Auto" keeps the driver's current format, which is the right default for
    // a webcam and the only option when the node advertises nothing.
    m_formatCombo->insertItem(0, QStringLiteral("Auto"));
    const int vidx = m_formatCombo->findText(prev.isEmpty() ? "Auto" : prev);
    m_formatCombo->setCurrentIndex(vidx >= 0 ? vidx : 0);
    return;
  }
#endif

  caps::FormatList master;
  for(const char* tok : {"720p5994",  "720p60",    "1080p2398", "1080p24",
                         "1080p25",   "1080p2997", "1080p30",   "1080p50",
                         "1080p5994", "1080p60",   "1080i50",   "1080i5994",
                         "1080i60",   "2160p25",   "2160p2997", "2160p30",
                         "2160p50",   "2160p5994", "2160p60"})
    master.push_back({QString::fromLatin1(tok), QString::fromLatin1(tok)});

  // Keep only what the selected card supports (fail-open to the full list).
  const int devIdx = m_deviceCombo->currentData().toInt();
  for(const auto& e :
      caps::filterVideoFormats(currentVendor(), devIdx, /*forOutput=*/false, master))
    m_formatCombo->addItem(e.second);

  // Follow the wire: open at whatever resolution the input currently carries and
  // adopt live changes. DeckLink reads it from IDeckLinkStatus; AJA/Magewell/
  // Deltacast already auto-detect their incoming signal.
  m_formatCombo->insertItem(0, QStringLiteral("Auto"));

  const QString def = "1080p5994";
  int idx = m_formatCombo->findText(prev.isEmpty() ? def : prev);
  if(idx < 0)
    idx = m_formatCombo->findText(def);
  if(idx >= 0)
    m_formatCombo->setCurrentIndex(idx);
}

Device::DeviceSettings VideoInputSettingsWidget::getSettings() const
{
  Device::DeviceSettings s;
  s.name = m_deviceNameEdit->text();
  s.protocol = VideoInputProtocolFactory::static_concreteKey();
  VideoInputSettings set;
  set.vendor = currentVendor();
  set.deviceName = s.name;
  // V4L2 identifies a device by node path, every other vendor by index, so the
  // combo's data is a QString there and an int elsewhere. Reading it as an int
  // turned "/dev/video2" into 0 and always opened the first node.
  const auto devData = m_deviceCombo->currentData();
  if(set.vendor == Vendor::V4L2)
  {
    set.devicePath = devData.toString();
    set.deviceIndex = 0;
  }
  else
  {
    set.devicePath.clear();
    set.deviceIndex = std::max(0, devData.toInt());
  }
  set.channelIndex = m_channelCombo->currentData().toInt();
  set.rigPaths = selectedRigMembers().join(',');
  set.videoFormat = m_formatCombo->currentText();
  set.pixelFormat = m_pixelFormatCombo->currentData().toString();
  set.resolutionMode = m_resolutionModeCombo->currentData().toInt();
  set.routingMode = m_routingModeCombo->currentData().toInt();
  set.useRDMA = m_rdmaCheckbox->isChecked();
  s.deviceSpecificSettings = QVariant::fromValue(set);
  return s;
}

void VideoInputSettingsWidget::setSettings(const Device::DeviceSettings& s)
{
  m_deviceNameEdit->setText(s.name);
  auto set = s.deviceSpecificSettings.value<VideoInputSettings>();

  int vIdx = m_vendorCombo->findData(static_cast<int>(set.vendor));
  if(vIdx >= 0)
    m_vendorCombo->setCurrentIndex(vIdx);
  onVendorChanged();

  const int deviceIdx = set.vendor == Vendor::V4L2
                            ? m_deviceCombo->findData(set.devicePath)
                            : m_deviceCombo->findData(set.deviceIndex);
  if(deviceIdx >= 0)
    m_deviceCombo->setCurrentIndex(deviceIdx);
  for(int i = 0; i < m_channelCombo->count(); ++i)
    if(m_channelCombo->itemData(i).toInt() == set.channelIndex)
      m_channelCombo->setCurrentIndex(i);
  // After the device combo, so the primary is known and excluded from its own
  // rig; the selection is kept whole even where a member is not plugged in.
  m_rigSelection = set.rigPaths.split(',', Qt::SkipEmptyParts);
  for(auto& t : m_rigSelection)
    t = t.trimmed();
  m_rigSelection.removeAll(QString{});
  m_rigSelectionVendor = set.vendor;
  refreshRigList(false);
  m_formatCombo->setCurrentText(set.videoFormat);
  int pfIdx = m_pixelFormatCombo->findData(set.pixelFormat);
  if(pfIdx >= 0)
    m_pixelFormatCombo->setCurrentIndex(pfIdx);
  for(int i = 0; i < m_resolutionModeCombo->count(); ++i)
    if(m_resolutionModeCombo->itemData(i).toInt() == set.resolutionMode)
      m_resolutionModeCombo->setCurrentIndex(i);
  for(int i = 0; i < m_routingModeCombo->count(); ++i)
    if(m_routingModeCombo->itemData(i).toInt() == set.routingMode)
      m_routingModeCombo->setCurrentIndex(i);
  m_rdmaCheckbox->setChecked(set.useRDMA);
}

// =============================================================================
// Per-vendor enumerators
// =============================================================================

namespace
{
#if defined(SCORE_HAS_AJA)
class AjaVideoInputEnumerator final : public Device::DeviceEnumerator
{
public:
  void enumerate(
      std::function<void(const QString&, const Device::DeviceSettings&)> func)
      const override
  {
    CNTV2DeviceScanner scanner;
    for(unsigned i = 0; i < scanner.GetNumDevices(); ++i)
    {
      NTV2DeviceInfo info;
      if(!scanner.GetDeviceInfo(i, info))
        continue;
      Device::DeviceSettings s;
      s.name = QString::fromStdString(info.deviceIdentifier);
      s.protocol = VideoInputProtocolFactory::static_concreteKey();
      VideoInputSettings set;
      set.vendor = Vendor::AJA;
      set.deviceName = s.name;
      set.deviceIndex = static_cast<int>(i);
      s.deviceSpecificSettings = QVariant::fromValue(set);
      func(s.name, s);
    }
  }
};
#endif

#if defined(SCORE_HAS_DECKLINK)
class DeckLinkVideoInputEnumerator final : public Device::DeviceEnumerator
{
public:
  void enumerate(
      std::function<void(const QString&, const Device::DeviceSettings&)> func)
      const override
  {
    Gfx::DeckLink::ensureComInit();
    for(const auto& dev : Gfx::DeckLink::enumerateDevices())
    {
      if(!dev.canInput)
        continue;
      Device::DeviceSettings s;
      s.name = QString::fromStdString(dev.displayName);
      s.protocol = VideoInputProtocolFactory::static_concreteKey();
      VideoInputSettings set;
      set.vendor = Vendor::DeckLink;
      set.deviceName = s.name;
      set.deviceIndex = dev.index;
      s.deviceSpecificSettings = QVariant::fromValue(set);
      func(s.name, s);
    }
  }
};
#endif

#if defined(SCORE_HAS_DELTACAST)
class DeltacastVideoInputEnumerator final : public Device::DeviceEnumerator
{
public:
  void enumerate(
      std::function<void(const QString&, const Device::DeviceSettings&)> func)
      const override
  {
    Gfx::Deltacast::ensureVhdInit();
    for(const auto& dev : Gfx::Deltacast::enumerateDevices())
    {
      if(!dev.canInput)
        continue;
      Device::DeviceSettings s;
      s.name = QString::fromStdString(dev.displayName);
      s.protocol = VideoInputProtocolFactory::static_concreteKey();
      VideoInputSettings set;
      set.vendor = Vendor::Deltacast;
      set.deviceName = s.name;
      set.deviceIndex = dev.index;
      s.deviceSpecificSettings = QVariant::fromValue(set);
      func(s.name, s);
    }
  }
};
#endif

#if defined(SCORE_HAS_BLUEFISH)
class BluefishVideoInputEnumerator final : public Device::DeviceEnumerator
{
public:
  void enumerate(
      std::function<void(const QString&, const Device::DeviceSettings&)> func)
      const override
  {
    Gfx::Bluefish::ensureBlueInit();
    for(const auto& dev : Gfx::Bluefish::enumerateDevices())
    {
      if(!dev.canInput)
        continue;
      Device::DeviceSettings s;
      s.name = QString::fromStdString(dev.displayName);
      s.protocol = VideoInputProtocolFactory::static_concreteKey();
      VideoInputSettings set;
      set.vendor = Vendor::Bluefish;
      set.deviceName = s.name;
      set.deviceIndex = dev.index;
      s.deviceSpecificSettings = QVariant::fromValue(set);
      func(s.name, s);
    }
  }
};
#endif

/// Device names have their own character set -- no '/', no ',' -- and must not
/// collide, so the path cannot be smuggled in to disambiguate. `.1`, `.2` is
/// how the rest of score numbers siblings.
static QString uniqueDeviceName(const QString& base, std::vector<std::string>& taken)
{
  std::string name = base.toStdString();
  ossia::net::sanitize_device_name(name);
  name = ossia::net::sanitize_name(name, taken);
  taken.push_back(name);
  return QString::fromStdString(name);
}

#if defined(SCORE_HAS_V4L2)
/// A name for the camera rather than for the plumbing behind it.
///
/// V4L2's card string is whatever the driver felt like: a USB webcam gives its
/// product name, but Tegra's VI driver gives "vi-output, imx676 9-001a" -- the
/// pipeline entity, the sensor, and its i2c address. Only the middle part names
/// the camera.
static QString v4l2FriendlyName(const Gfx::V4L2::DeviceInfo& dev)
{
  QString card = QString::fromStdString(dev.card).trimmed();
  if(const auto comma = card.lastIndexOf(','); comma >= 0)
    card = card.mid(comma + 1).trimmed();
  static const QRegularExpression i2cAddress{R"(\s+\d+-[0-9a-fA-F]{4}$)"};
  card.remove(i2cAddress);
  if(card.isEmpty())
    card = QString::fromStdString(dev.path).section('/', -1);
  return card;
}

class V4L2VideoInputEnumerator final : public Device::DeviceEnumerator
{
public:
  void enumerate(
      std::function<void(const QString&, const Device::DeviceSettings&)> func)
      const override
  {
    std::vector<std::string> taken;
    for(const auto& dev : Gfx::V4L2::enumerateDevices())
    {
      if(!dev.canCapture)
        continue;
      Device::DeviceSettings s;
      // The card name alone is ambiguous -- a UVC camera exposes several nodes
      // under one card -- so the path disambiguates the label. It stays out of
      // the name: '/' is not a legal device character and would arrive as
      // "(_dev_video0)" glued to the end of every camera.
      const QString label
          = QString::fromStdString(dev.card + " (" + dev.path + ")");
      s.name = uniqueDeviceName(v4l2FriendlyName(dev), taken);
      s.protocol = VideoInputProtocolFactory::static_concreteKey();
      VideoInputSettings set;
      set.vendor = Vendor::V4L2;
      // The node goes in devicePath. Putting it in deviceName was the old
      // convention and it does not survive the settings widget, which
      // overwrites deviceName with whatever the device is called in score --
      // after which every enumerated camera fell back to /dev/video0 and the
      // second one collided with the first.
      set.devicePath = QString::fromStdString(dev.path);
      set.deviceName = s.name;
      s.deviceSpecificSettings = QVariant::fromValue(set);
      func(label, s);
    }
  }
};
#endif

#if defined(SCORE_HAS_ARGUS)
class ArgusVideoInputEnumerator final : public Device::DeviceEnumerator
{
public:
  void enumerate(
      std::function<void(const QString&, const Device::DeviceSettings&)> func)
      const override
  {
    // Nothing to offer without a provider: on a Tegra whose daemon is down
    // every sensor would be listed and none would open.
    if(!Gfx::Argus::argusAvailable())
      return;

    std::vector<std::string> taken;
    for(const auto& cam : Gfx::Argus::argusCameras())
    {
      Device::DeviceSettings s;
      // The label carries the sensor index because the model repeats across a
      // rig; the device name must not, because it is an address and two
      // sensors of the same model are told apart by the ".1" suffix instead.
      const QString label = QString("%1 (sensor %2)")
                                .arg(QString::fromStdString(cam.model))
                                .arg(cam.index);
      s.name = uniqueDeviceName(QString::fromStdString(cam.model), taken);
      s.protocol = VideoInputProtocolFactory::static_concreteKey();
      VideoInputSettings set;
      set.vendor = Vendor::Argus;
      // An Argus sensor is addressed by provider index; it has no device node,
      // so devicePath stays empty and deviceIndex carries the identity.
      set.deviceIndex = int(cam.index);
      set.deviceName = s.name;
      s.deviceSpecificSettings = QVariant::fromValue(set);
      func(label, s);
    }
  }
};
#endif

#if defined(SCORE_HAS_MAGEWELL)
class MagewellVideoInputEnumerator final : public Device::DeviceEnumerator
{
public:
  void enumerate(
      std::function<void(const QString&, const Device::DeviceSettings&)> func)
      const override
  {
    Gfx::Magewell::ensureMwInit();
    for(const auto& dev : Gfx::Magewell::enumerateDevices())
    {
      if(!dev.canInput)
        continue;
      Device::DeviceSettings s;
      s.name = QString::fromStdString(dev.displayName);
      s.protocol = VideoInputProtocolFactory::static_concreteKey();
      VideoInputSettings set;
      set.vendor = Vendor::Magewell;
      set.deviceName = s.name;
      set.deviceIndex = dev.index;
      s.deviceSpecificSettings = QVariant::fromValue(set);
      func(s.name, s);
    }
  }
};
#endif
} // namespace

Device::DeviceEnumerators
VideoInputProtocolFactory::getEnumerators(const score::DocumentContext&) const
{
  Device::DeviceEnumerators e;
#if defined(SCORE_HAS_AJA)
  e.push_back({"AJA", new AjaVideoInputEnumerator});
#endif
#if defined(SCORE_HAS_DECKLINK)
  e.push_back({"DeckLink", new DeckLinkVideoInputEnumerator});
#endif
#if defined(SCORE_HAS_DELTACAST)
  e.push_back({"DELTACAST", new DeltacastVideoInputEnumerator});
#endif
#if defined(SCORE_HAS_BLUEFISH)
  e.push_back({"Bluefish444", new BluefishVideoInputEnumerator});
#endif
#if defined(SCORE_HAS_MAGEWELL)
  e.push_back({"Magewell", new MagewellVideoInputEnumerator});
#endif
#if defined(SCORE_HAS_V4L2)
  e.push_back({"V4L2", new V4L2VideoInputEnumerator});
#endif
#if defined(SCORE_HAS_ARGUS)
  e.push_back({"NVIDIA Argus", new ArgusVideoInputEnumerator});
#endif
  return e;
}

} // namespace Gfx::VideoIO
