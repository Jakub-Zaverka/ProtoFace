int main(int argc,char** argv){
  assert(argc==2);Graphics g;g.assets.root=argv[1];Settings settings;Face face;
  int cases=0;
  const Asset all[]={Asset::Clock,Asset::Name,Asset::Nose,Asset::SadEye,Asset::QuestionFull,Asset::Angry,Asset::Annoyed,Asset::Danger,Asset::Night,Asset::Slots};
  for(Asset a:all)for(uint32_t t=0;t<9600;t+=37){
    Graphics::Layer before,after;
    before.bitmap.width=after.bitmap.width=(a==Asset::Nose||a==Asset::SadEye||a==Asset::Angry||a==Asset::Annoyed)?32:64;
    before.bitmap.height=after.bitmap.height=before.bitmap.width==32?16:32;
    before.bitmap.pixels.resize(before.bitmap.width*before.bitmap.height);after.bitmap.pixels.resize(before.bitmap.pixels.size());
    face.slots.status.spinning=t<3000;
    face.slots.status.outcome=t%2?SlotOutcome::Pair:SlotOutcome::Miss;
    face.slots.status.hasResult=t>=3000;face.slots.finishedAt=3000;
    for(int i=0;i<3;i++)face.slots.position[i]=float((t*(i+1))%6000)/1000.f;
    settings.set(NoseBreathing,t%2);settings.set(WhiskerWind,t%3);
    std::string clock=t%2?"12:34":"09:58";
    g.legacy(before,a,face,clock,t,settings);
    if(a==Asset::Name||a==Asset::QuestionFull||a==Asset::Angry||a==Asset::Annoyed||a==Asset::Danger){
      after.bitmap.pixels=g.assets.image(a)->pixels;
    }else g.dynamic(after,a,face,clock,t,settings);
    if(before.bitmap.pixels!=after.bitmap.pixels){
      int count=0;for(size_t i=0;i<before.bitmap.pixels.size();i++)if(before.bitmap.pixels[i]!=after.bitmap.pixels[i])++count;
      std::cerr<<assetName(a)<<" at "<<t<<" ms differs in "<<count<<" pixels\n";return 1;
    }
    ++cases;
  }
  std::cout<<cases<<" BMP render snapshots match the previous renderer pixel-for-pixel\n";
}
