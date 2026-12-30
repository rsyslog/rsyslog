# SPDX-License-Identifier: Apache-2.0
# call this via "python[3] script name"
import os
import socket
import sys
from pysnmp.entity import engine, config
from pysnmp.carrier.asyncore.dgram import udp
from pysnmp.entity.rfc3413 import ntfrcv
from pysnmp.smi import builder, view, compiler, rfc1902
from pyasn1.type.univ import OctetString

# Global variables
snmpport = 10162
snmpip = "127.0.0.1"
szOutputfile = "snmp.out"
szSnmpLogfile = "snmp_server.log"

# For vrebose output
bDebug = False

# Read command line params
if len(sys.argv) > 1:
    snmpport = int(sys.argv[1])
if len(sys.argv) > 2:
    snmpip = sys.argv[2]
if len(sys.argv) > 3:
    szOutputfile = sys.argv[3]
if len(sys.argv) > 4:
    szSnmpLogfile = sys.argv[4]

# Create output files
with open(szOutputfile, "w+") as outputFile:
    with open(szSnmpLogfile, "a+") as logFile:
        # Assemble MIB viewer
        mibBuilder = builder.MibBuilder()
        compiler.addMibCompiler(mibBuilder, sources=['file:///usr/share/snmp/mibs',
                                'file:///var/lib/snmp/mibs', '/usr/local/share/snmp/mibs/'])
        mibViewController = view.MibViewController(mibBuilder)
        # Pre-load MIB modules we expect to work with
        try:
            mibBuilder.loadModules('SNMPv2-MIB', 'SNMP-COMMUNITY-MIB', 'SYSLOG-MSG-MIB')
        except Exception:
            print("Failed loading MIBs")

        # Create SNMP engine with autogenernated engineID and pre-bound to socket transport dispatcher
        snmpEngine = engine.SnmpEngine()

        # Transport setup
        # UDP over IPv4, add listening interface/port
        # asyncore enables address reuse. Tests require exclusive ownership.
        transport = udp.UdpTransport()
        transport.socket.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 0)
        transport.openServerMode((snmpip, snmpport))
        config.addTransport(snmpEngine, udp.domainName + (1,), transport)
        snmpport = transport.socket.getsockname()[1]

        # SNMPv1/2c setup
        # SecurityName <-> CommunityName mapping
        config.addV1System(snmpEngine, 'my-area', 'public')

        print("Started SNMP Trap Receiver: %s, %s, Output: %s" % (snmpport, snmpip, szOutputfile))
        logFile.write("Started SNMP Trap Receiver: %s, %s, Output: %s" % (snmpport, snmpip, szOutputfile))
        logFile.flush()

        # Callback function for receiving notifications
        # noinspection PyUnusedLocal,PyUnusedLocal,PyUnusedLocal
        def cbReceiverSnmp(snmpEngine, stateReference, contextEngineId, contextName, varBinds, cbCtx):
            transportDomain, transportAddress = snmpEngine.msgAndPduDsp.getTransportInfo(stateReference)
            if (bDebug):
                szDebug = str(
                    "Notification From: %s, Domain: %s, SNMP Engine: %s, Context: %s" %
                    (transportAddress, transportDomain, contextEngineId.prettyPrint(),
                     contextName.prettyPrint()))
                print(szDebug)
                logFile.write(szDebug)
                logFile.flush()

            # Create output String
            szOut = "Trap Source{}, Trap OID {}".format(transportAddress, transportDomain)

            varBinds = [rfc1902.ObjectType(rfc1902.ObjectIdentity(
                x[0]), x[1]).resolveWithMib(mibViewController) for x in varBinds]

            for name, val in varBinds:
                # Append to output String
                szOut = szOut + ", Oid: {}, Value: {}".format(name.prettyPrint(), val.prettyPrint())

                if isinstance(val, OctetString):
                    if (name.prettyPrint() != "SNMP-COMMUNITY-MIB::snmpTrapAddress.0"):
                        szOctets = val.asOctets()  # .rstrip('\r').rstrip('\n')
                        szOut = szOut + ", Octets: {}".format(szOctets)
                if (bDebug):
                    print('%s = %s' % (name.prettyPrint(), val.prettyPrint()))
            outputFile.write(szOut)
            if "\n" not in szOut:
                outputFile.write("\n")
            outputFile.flush()

        # Register SNMP Application at the SNMP engine
        ntfrcv.NotificationReceiver(snmpEngine, cbReceiverSnmp)

        # this job would never finish
        snmpEngine.transportDispatcher.jobStarted(1)

        # asyncore binds synchronously. Publish only after installing the callback.
        with open(szSnmpLogfile + ".started", "w") as marker:
            marker.write(str(os.getpid()))
        with open(szSnmpLogfile + ".port.tmp", "w") as port_file:
            port_file.write(str(snmpport))
        os.rename(szSnmpLogfile + ".port.tmp", szSnmpLogfile + ".port")

        def cleanup_started_file():
            try:
                os.remove(szSnmpLogfile + ".started")
            except OSError:
                # The marker is best-effort cleanup; shutdown must continue if it
                # is already gone or cannot be removed.
                pass

        # Run I/O dispatcher which would receive queries and send confirmations
        try:
            snmpEngine.transportDispatcher.runDispatcher()
        except KeyboardInterrupt:
            print("Received keyboard interrupt, shutting down")
        finally:
            cleanup_started_file()
            snmpEngine.transportDispatcher.closeDispatcher()
