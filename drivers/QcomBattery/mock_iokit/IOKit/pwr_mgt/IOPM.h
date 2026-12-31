// SPDX-License-Identifier: BSD-2-Clause-Patent
//
// mock_iokit -- IOPM.h subset (IOKit/pwr_mgt/IOPM.h, xnu-4903).
// Only the IOPMPowerSource property keys the battery shell publishes are
// declared here, with the exact strings of the real header.

#ifndef MOCK_IOKIT_PWR_MGT_IOPM_H
#define MOCK_IOKIT_PWR_MGT_IOPM_H

#include <IOKit/IOTypes.h>

#define kIOPMPSExternalConnectedKey     "ExternalConnected"
#define kIOPMPSExternalChargeCapableKey "ExternalChargeCapable"
#define kIOPMPSBatteryInstalledKey      "BatteryInstalled"
#define kIOPMPSIsChargingKey            "IsCharging"
#define kIOPMFullyChargedKey            "FullyCharged"
#define kIOPMPSAtWarnLevelKey           "AtWarnLevel"
#define kIOPMPSAtCriticalLevelKey       "AtCriticalLevel"
#define kIOPMPSCurrentCapacityKey       "CurrentCapacity"
#define kIOPMPSMaxCapacityKey           "MaxCapacity"
#define kIOPMPSTimeRemainingKey         "TimeRemaining"
#define kIOPMPSAmperageKey              "Amperage"
#define kIOPMPSVoltageKey               "Voltage"
#define kIOPMPSCycleCountKey            "CycleCount"
#define kIOPMPSAdapterInfoKey           "AdapterInfo"
#define kIOPMPSLocationKey              "Location"
#define kIOPMPSErrorConditionKey        "ErrorCondition"
#define kIOPMPSManufacturerKey          "Manufacturer"
#define kIOPMPSModelKey                 "Model"
#define kIOPMPSSerialKey                "Serial"
#define kIOPMPSBatteryTemperatureKey    "Temperature"
#define kIOPMPSLegacyBatteryInfoKey     "LegacyBatteryInfo"

#define kIOPMPSLocationLeft  1001
#define kIOPMPSLocationRight 1002

#endif  // MOCK_IOKIT_PWR_MGT_IOPM_H
