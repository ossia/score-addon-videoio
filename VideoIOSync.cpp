#include "VideoIOSync.hpp"

#include <VideoInput.hpp>
#include <VideoOutput.hpp>

#include <Sync/BuiltinEndpoints.hpp>

namespace Gfx::VideoIO
{
QString TimecodeSyncFactory::kind() const
{
  return QStringLiteral("video-timecode");
}
QString TimecodeSyncFactory::prettyName() const
{
  return QObject::tr("Video timecode");
}
QString TimecodeSyncFactory::shortName() const
{
  return QStringLiteral("Timecode");
}
bool TimecodeSyncFactory::isClock() const
{
  return true;
}
bool TimecodeSyncFactory::supports(const UuidKey<Device::ProtocolFactory>& p) const
{
  return p == VideoInputProtocolFactory::static_concreteKey()
         || p == VideoOutputProtocolFactory::static_concreteKey();
}
bool TimecodeSyncFactory::canReceive(const UuidKey<Device::ProtocolFactory>& p) const
{
  return p == VideoInputProtocolFactory::static_concreteKey();
}
bool TimecodeSyncFactory::canSend(const UuidKey<Device::ProtocolFactory>& p) const
{
  return p == VideoOutputProtocolFactory::static_concreteKey();
}
std::vector<Sync::Option> TimecodeSyncFactory::options() const
{
  Sync::Option offset{
      "offset", QObject::tr("Offset"), Sync::Option::Double, "0", {}, {}, -86400, 86400};
  offset.suffix = QStringLiteral(" s");
  offset.sendOnly = true;
  return {offset};
}
std::shared_ptr<ossia::sync::endpoint> TimecodeSyncFactory::make(
    Device::DeviceInterface& dev, const Device::SyncEndpointSettings& s) const
{
  if(auto in = dynamic_cast<VideoInputDevice*>(&dev))
    return in->timecode();
  if(auto out = dynamic_cast<VideoOutputDevice*>(&dev))
  {
    out->timecode()->set_offset(option(s, "offset").toDouble());
    return out->timecode();
  }
  return {};
}
}
