# REQUIREMENTS:
SocketCanGateway is a gateway that connects CAN networks with Ethernet based networking protocols. gRPC is the first one to start with. This component is responsible for tx/rx of CAN frames but send the frames over Ethernet protocols. The code here must be written in C++, the build system must be CMake + Conan based.

Expected behavior:
1) This component upon initialization must look for all socket CAN devices (canX or vcanX, where X is the device number) and open them.
2) Up on successful initialization, the component must start listening for CAN frames in a separate thread for each opened device.
3) The component must send the received CAN frames over Ethernet protocols:
  3-a) gRPC
4) The packing of message between CAN to Ethernet protocols must use the defined .proto files.
5) In general the behavior must be event driven, that is when a CAN message is received, the packing must happen as per the .proto file and sent it over to gRPC and vice versa.
6) For safety reasons, if there are no messages received from CAN that would otherwise trigger the protobuf messages for over 1 second period, then the last known best values of those buffers shall be sent for every 1 second of no receiption case.


## Initial .proto files
The SocketCanGatewy project must have these .protofiles
1. ClusterUiBasic.proto. 
2. TBD

### ClusterUiBasic.proto Structure
The following CAN messages in ../AutoNET/networks/CAN/AutoNET.dbc files can be packed into one .proto buffer and sent / exchanged with gRPC:
1. DrivetrainStatus
2. EngineHealth
3. FuelRange
4. VehicleStatus
