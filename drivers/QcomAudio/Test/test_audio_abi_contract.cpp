// Regression against the real driver/core and existing IOKit boundary mock.
#include <mach/message.h>
#define main audio_legacy_test_main
#include <test_qcom_audio_nullsink_driver_host.cpp>
#undef main

static void cvalBytes(uint32_t control, uint32_t value) {
  uint8_t wire[136];
  std::memset(wire, 0xa5, sizeof(wire));
  int32_t option = 0;
  uint32_t timeout = 99;
  CHECK(mock_note_count() == 1u);
  CHECK(mock_note_copy(0u, wire, sizeof(wire), &option, &timeout) == 64u);
  // Independent little-endian header/count/record fixture, including all zeros.
  uint8_t expected[64] = {
      0,0x11,0,0, 0x40,0,0,0, 0,0,0,0, 0x04,0x01,0,0,
      0,0,0,0, 0x6c,0x61,0x76,0x63, 0,0,0,0, 1,0,0,0,
      0,0,0,0, 0x6c,0x61,0x76,0x63, 0,0,0,0, 0,0,0,0,
      0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0};
  for (unsigned i = 0; i < 4; ++i) {
    expected[32+i] = static_cast<uint8_t>(control >> (8*i));
    expected[40+i] = static_cast<uint8_t>(value >> (8*i));
  }
  for (unsigned i = 0; i < 64; ++i) { CHECK(wire[i] == expected[i]); }
  for (unsigned i = 64; i < sizeof(wire); ++i) { CHECK(wire[i] == 0xa5); }
  CHECK(option == MACH_SEND_TIMEOUT);
  CHECK(timeout == MACH_MSG_TIMEOUT_NONE);
  uint8_t kernel[72] = {};
  CHECK(mock_note_kernel_copy(0u,kernel,sizeof(kernel)) == 72u);
  CHECK(loadLe32(kernel)==19u && loadLe32(kernel+4)==72u);
  CHECK(loadLe64(kernel+8)==0x104u && loadLe64(kernel+16)==0u);
  CHECK(loadLe32(kernel+24)==0u && loadLe32(kernel+28)==kNoteCval);
  for(unsigned i=24;i<64;++i)CHECK(kernel[i+8]==expected[i]);
}

static void wireFormat(uint8_t *p, bool input) {
  std::memset(p, 0, 40);
  storeLe64(p, sampleRateQ32(48000u));
  storeLe32(p+8, kFourccLpcm);
  storeLe32(p+12, kFormatFlags);
  storeLe32(p+16, input ? kInputBytesPerFrame : kBytesPerPacket);
  storeLe32(p+20, kFramesPerPacket);
  storeLe32(p+24, input ? kInputBytesPerFrame : kBytesPerFrame);
  storeLe32(p+28, input ? kInputChannelsPerFrame : kChannelsPerFrame);
  storeLe32(p+32, kBitsPerChannel);
}

int main() {
  // No driver budget/pump reset before this cold start.
  mock_reset_boot_arg();
  KimitkAudioNullSinkDevice *closed = new KimitkAudioNullSinkDevice;
  CHECK(closed->init(nullptr));
  CHECK(!closed->start(nullptr));
  CHECK(mock_iomalloc_total() == 0u && mock_register_calls() == 0u);
  closed->release();
  mock_set_boot_arg(kBootArg, 1, 1);
  KimitkAudioNullSinkDevice *dev = new KimitkAudioNullSinkDevice;
  CHECK(dev->init(nullptr));
  CHECK(dev->start(nullptr));
  CHECK(mock_log_contains("start ok") == 1u);
  IOUserClient *uc = nullptr;
  CHECK(dev->newUserClient(0, nullptr, 0, &uc) == kIOReturnSuccess);
  CHECK(uc != nullptr);
  if (!uc) { return 1; }
  Device *d = dev->device();
  SelArgs s;
  selInit(&s); s.args.scalarInputCount=2; s.args.scalarOutputCount=1;
  s.scalarsIn[0]=305; s.scalarsIn[1]=36;
  const uint32_t skipped=native_qcom_audio_stats.note_skipped;
  CHECK(selCall(uc,2,&s)==kIOReturnSuccess);
  CHECK(native_qcom_audio_stats.note_skipped==skipped+1);
  CHECK(mock_note_count()==0);
  CHECK(uc->registerNotificationPort(0x104u,0u,io_user_reference_t(0))==kIOReturnSuccess);
  s.scalarsIn[1]=37; mock_note_clear();
  CHECK(selCall(uc,2,&s)==kIOReturnSuccess);
  CHECK(s.scalarsOut[0]==37 && deviceLevel(d)==37);
  cvalBytes(305,37);
  const uint32_t allocs=mock_iomalloc_total();
  selInit(&s); s.args.structureInputSize=8; s.args.structureOutputSize=12;
  storeLe32(s.structIn,305); storeLe32(s.structIn+4,38);
  std::memset(s.structOut,0xa5,sizeof(s.structOut)); mock_note_clear();
  CHECK(selCall(uc,8,&s)==kIOReturnSuccess);
  CHECK(s.args.structureOutputSize==4);
  CHECK(loadLe32(s.structOut)==38 && deviceLevel(d)==38);
  for (unsigned i=4;i<sizeof(s.structOut);++i) CHECK(s.structOut[i]==0xa5);
  cvalBytes(305,38);
  CHECK(mock_iomalloc_total()==allocs);
  // Failure never changes level, output bytes, or sends a note.
  for (unsigned scenario=0;scenario<10;++scenario) {
    selInit(&s); s.args.structureInputSize=8; s.args.structureOutputSize=4;
    storeLe32(s.structIn,305);storeLe32(s.structIn+4,39);
    std::memset(s.structOut,0xa5,sizeof(s.structOut));
    if(scenario==0)s.args.structureInputSize=7;
    if(scenario==1)s.args.structureInputSize=12;
    if(scenario==2)s.args.structureOutputSize=3;
    if(scenario==3)s.nullStructIn=true;
    if(scenario==4)s.nullStructOut=true;
    if(scenario==5){s.args.scalarInputCount=2;s.args.scalarOutputCount=1;s.scalarsIn[0]=305;s.scalarsIn[1]=39;s.args.structureInputSize=0;s.args.structureOutputSize=0;}
    if(scenario==6)storeLe32(s.structIn,999);
    if(scenario==7)storeLe32(s.structIn+4,101);
    if(scenario==8)s.args.structureInputDescriptor=reinterpret_cast<IOMemoryDescriptor*>(1);
    if(scenario==9)s.args.structureOutputDescriptor=reinterpret_cast<IOMemoryDescriptor*>(1);
    mock_note_clear();
    CHECK(selCall(uc,8,&s)!=kIOReturnSuccess);
    CHECK(deviceLevel(d)==38);CHECK(mock_note_count()==0);
    for(unsigned i=0;i<sizeof(s.structOut);++i)CHECK(s.structOut[i]==0xa5);
  }
  for(unsigned control=303;control<=304;++control){
    selInit(&s);s.args.structureInputSize=8;s.args.structureOutputSize=4;
    storeLe32(s.structIn,control);storeLe32(s.structIn+4,1);mock_note_clear();
    CHECK(selCall(uc,8,&s)==kIOReturnSuccess);CHECK(loadLe32(s.structOut)==1);
    cvalBytes(control,1);
  }
  const uint32_t sent=native_qcom_audio_stats.notes_sent, refused=native_qcom_audio_stats.note_refused;
  mock_note_set_send_result(-7);mock_note_clear();
  selInit(&s);s.args.scalarInputCount=2;s.args.scalarOutputCount=1;s.scalarsIn[0]=305;s.scalarsIn[1]=40;
  CHECK(selCall(uc,2,&s)==kIOReturnSuccess);CHECK(deviceLevel(d)==40);
  CHECK(mock_note_count()==0 && native_qcom_audio_stats.notes_sent==sent);
  CHECK(native_qcom_audio_stats.note_refused==refused+1);mock_note_set_send_result(0);
  const uint32_t maps=d->status_maps;
  selInit(&s);s.args.structureInputSize=8;storeLe64(s.structIn,sampleRateQ32(48000));
  CHECK(selCall(uc,4,&s)==kIOReturnSuccess);CHECK(d->status_maps==maps);
  storeLe64(s.structIn,sampleRateQ32(44100));CHECK(selCall(uc,4,&s)==kIOReturnUnsupported);
  storeLe64(s.structIn,kSampleRateBits);CHECK(selCall(uc,4,&s)==kIOReturnUnsupported);
  selInit(&s);s.args.structureOutputSize=8;CHECK(selCall(uc,4,&s)==kIOReturnBadArgument);
  for(unsigned input=0;input<2;++input){
    selInit(&s);s.args.scalarInputCount=1;s.args.structureInputSize=40;
    s.scalarsIn[0]=input?d->config.input_stream_id:d->config.output_stream_id;wireFormat(s.structIn,input!=0);
    CHECK(selCall(uc,5,&s)==kIOReturnSuccess);
    const uint32_t formats=d->format_changes;
    s.scalarsIn[0]=999;CHECK(selCall(uc,5,&s)==kIOReturnNotFound);CHECK(d->format_changes==formats);
    s.scalarsIn[0]=input?d->config.output_stream_id:d->config.input_stream_id;
    CHECK(selCall(uc,5,&s)==kIOReturnUnsupported);CHECK(d->format_changes==formats);
  }
  CHECK(d->input_format_changes==1);
  const uint32_t starts=d->start_io_calls, running=d->sink.io_running;
  for(unsigned sel=10;sel<=12;++sel){
    selInit(&s);s.args.scalarInputCount=sel==12?2:1;s.args.scalarOutputCount=sel==12?0:1;
    s.scalarsIn[0]=7;s.scalarsIn[1]=sampleRateQ32(48000);s.scalarsOut[0]=0x123456789abcdef0ull;
    CHECK(selCall(uc,sel,&s)==kIOReturnUnsupported);CHECK(s.scalarsOut[0]==0x123456789abcdef0ull);
    CHECK(d->start_io_calls==starts && d->sink.io_running==running);
  }
  CHECK(mock_log_contains("start ok")==1);
  std::printf("cold-boot start ok + cval/selector ABI contracts in same process\n");
  CHECK(uc->clientClose()==kIOReturnSuccess);uc->release();dev->stop(nullptr);dev->release();
  CHECK(mock_iomalloc_live()==0 && mock_iolock_live()==0 && mock_buf_live()==0);
  CHECK(mock_iolock_lock_calls()==mock_iolock_unlock_calls());
  std::printf("audio ABI contracts: %d checks, %d failures\n",g_checks,g_failures);
  return g_failures?1:0;
}
