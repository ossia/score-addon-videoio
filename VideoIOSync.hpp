#pragma once
#include <Sync/EndpointFactory.hpp>

namespace Gfx::VideoIO
{
//! The timecode SDI frames carry (RP188), on Direct Video I/O devices
class TimecodeSyncFactory final : public Sync::EndpointFactory
{
  SCORE_CONCRETE("6c1a4e93-0b5d-4f8a-c37e-9d4f1b2e5ea6")
public:
  QString kind() const override;
  QString nodeName() const override { return QStringLiteral("timecode"); }
  QString prettyName() const override;
  QString shortName() const override;
  bool isClock() const override;
  bool supports(const UuidKey<Device::ProtocolFactory>& p) const override;
  bool canReceive(const UuidKey<Device::ProtocolFactory>& p) const override;
  bool canSend(const UuidKey<Device::ProtocolFactory>& p) const override;
  std::vector<Sync::Option> options() const override;
  std::shared_ptr<ossia::sync::endpoint>
  make(Device::DeviceInterface& dev, const Device::SyncEndpointSettings& s) const override;
};
}
