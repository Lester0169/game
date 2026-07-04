#include <SFML/Graphics.hpp>
#include <cmath>
#include <vector>
#include <string>
#include <cstdlib>
#include <ctime>
#include <sstream>
#include <algorithm>

const int   WIN_W     = 900;
const int   WIN_H     = 600;
const float GRASS_H   = 80.f;
const float MOWER_SPD = 200.f;
const float CHAIN_LEN = 420.f;
const float BALL_R    = 18.f;
const float COLLECT_R = 26.f;
const float ROCK_R    = 22.f;
const float GRAVITY   = 500.f;
const int   GAME_TIME = 60;
const float FREE_TIME = 1.4f;   // seconds before auto-retract starts
const float RETRACT_FORCE = 700.f; // pull-back strength

float vlen(sf::Vector2f v){ return std::sqrt(v.x*v.x+v.y*v.y); }
sf::Vector2f vnorm(sf::Vector2f v){ float l=vlen(v); return l>0.f?v/l:sf::Vector2f{}; }

enum class ItemKind { Gem, Coin, Boost };

struct Item {
    sf::Vector2f pos; ItemKind kind; bool alive=true; float pulse=0.f;
    sf::Color colour() const {
        if(kind==ItemKind::Gem)  return {80,200,255,255};
        if(kind==ItemKind::Coin) return {255,200,40,255};
        return {255,80,80,255};
    }
    int points() const { return kind==ItemKind::Gem?50:kind==ItemKind::Coin?10:5; }
};

struct Rock { sf::Vector2f pos; bool stunned=false; float stunTimer=0.f; };

// Chain states
enum class ChainState {
    Attached,    // ball hangs on chain, swings normally
    Free,        // ball released, swinging freely under gravity
    Retracting   // ball being pulled back toward mower
};

struct Mower {
    sf::Vector2f pos, vel, ballPos, ballVel;
    bool  boosted=false; float boostTimer=0.f;
    ChainState chainState = ChainState::Attached;
    float freeTimer = 0.f;   // counts up while free

    void init(sf::Vector2f p){
        pos=p; vel={};
        ballPos=p+sf::Vector2f{0.f,60.f};
        ballVel={}; chainState=ChainState::Attached; freeTimer=0.f;
    }
    float speed() const { return boosted?MOWER_SPD*2.1f:MOWER_SPD; }
};

struct Particle { sf::Vector2f pos,vel; sf::Color col; float life,maxLife; };
enum class State { Title, Playing, Paused, GameOver };

int main()
{
    std::srand((unsigned)std::time(nullptr));
    sf::RenderWindow win(sf::VideoMode({(unsigned)WIN_W,(unsigned)WIN_H}),"Mower Chain Collector");
    win.setFramerateLimit(60);

    sf::Font font;
    bool hasFont = font.openFromFile("assets/font.ttf");
    if(!hasFont) hasFont = font.openFromFile("C:/Windows/Fonts/arial.ttf");
    if(!hasFont) hasFont = font.openFromFile("C:/Windows/Fonts/calibri.ttf");

    // ── Shapes ────────────────────────────────────────────
    sf::RectangleShape mowerBody({58.f,28.f}); mowerBody.setFillColor({60,60,60,255}); mowerBody.setOrigin({29.f,14.f});
    sf::CircleShape wheelL(10.f), wheelR(10.f);
    wheelL.setFillColor({30,30,30,255}); wheelL.setOrigin({10.f,10.f});
    wheelR.setFillColor({30,30,30,255}); wheelR.setOrigin({10.f,10.f});
    sf::CircleShape riderHead(9.f); riderHead.setFillColor({255,190,120,255}); riderHead.setOrigin({9.f,9.f});
    sf::RectangleShape riderBody({14.f,18.f}); riderBody.setFillColor({240,100,50,255}); riderBody.setOrigin({7.f,0.f});

    sf::CircleShape ballShape(BALL_R); ballShape.setOrigin({BALL_R,BALL_R});

    // Diamond gem
    float gR = COLLECT_R+6.f;
    sf::ConvexShape gemShape(4);
    gemShape.setPoint(0,{0.f,-gR}); gemShape.setPoint(1,{gR*0.6f,0.f});
    gemShape.setPoint(2,{0.f,gR});  gemShape.setPoint(3,{-gR*0.6f,0.f});

    sf::CircleShape coinShape(COLLECT_R);     coinShape.setOrigin({COLLECT_R,COLLECT_R});
    sf::CircleShape boostShape(COLLECT_R-4.f); boostShape.setOrigin({COLLECT_R-4.f,COLLECT_R-4.f});
    sf::CircleShape rockShape(ROCK_R,7);      rockShape.setOrigin({ROCK_R,ROCK_R});
    sf::CircleShape partShape(4.f);           partShape.setOrigin({4.f,4.f});

    sf::RectangleShape hudPanel({(float)WIN_W,46.f}); hudPanel.setFillColor({15,15,40,210});
    sf::RectangleShape grass({(float)WIN_W,GRASS_H}); grass.setFillColor({60,140,60,255});
    sf::RectangleShape grassEdge({(float)WIN_W,6.f}); grassEdge.setPosition({0.f,GRASS_H-6.f}); grassEdge.setFillColor({40,100,40,255});

    State state = State::Title;
    Mower mower; int score=0,hiScore=0,lives=3; float timer=(float)GAME_TIME;
    std::vector<Item> items; std::vector<Rock> rocks; std::vector<Particle> particles;

    auto spawnWorld=[&](){
        items.clear(); rocks.clear(); float dy=GRASS_H+20.f;
        for(int i=0;i<4;i++){
            Item it; it.pos={80.f+(float)(std::rand()%(WIN_W-160)), dy+40.f+(float)(std::rand()%(WIN_H-(int)dy-100))};
            it.kind=ItemKind::Gem; items.push_back(it);
        }
        for(int i=0;i<4;i++){
            Item it; it.pos={80.f+(float)(std::rand()%(WIN_W-160)), dy+40.f+(float)(std::rand()%(WIN_H-(int)dy-100))};
            it.kind=ItemKind::Coin; items.push_back(it);
        }
        Item b; b.pos={100.f+(float)(std::rand()%(WIN_W-200)),dy+60.f+(float)(std::rand()%(WIN_H-(int)dy-120))}; b.kind=ItemKind::Boost; items.push_back(b);
        for(int i=0;i<4;i++){ Rock r; r.pos={100.f+(float)(std::rand()%(WIN_W-200)),dy+50.f+(float)(std::rand()%(WIN_H-(int)dy-100))}; rocks.push_back(r); }
    };

    auto startGame=[&](){
        mower.init({WIN_W/2.f,GRASS_H/2.f});
        score=0; timer=(float)GAME_TIME; lives=3;
        particles.clear(); spawnWorld(); state=State::Playing;
    };

    auto burst=[&](sf::Vector2f pos, sf::Color col, int n=8){
        for(int i=0;i<n;i++){
            Particle p; p.pos=pos;
            float ang=(std::rand()%360)*3.14159f/180.f, spd=80.f+std::rand()%140;
            p.vel={std::cos(ang)*spd,std::sin(ang)*spd}; p.col=col;
            p.life=p.maxLife=0.5f+(std::rand()%30)*0.01f; particles.push_back(p);
        }
    };

    sf::Clock clock;
    while(win.isOpen())
    {
        float dt=clock.restart().asSeconds(); if(dt>0.05f)dt=0.05f;

        while(const auto event=win.pollEvent()){
            if(event->is<sf::Event::Closed>()) win.close();
            if(const auto* kp=event->getIf<sf::Event::KeyPressed>()){
                using K=sf::Keyboard::Key;
                if(kp->code==K::Escape){
                    if(state==State::Playing) state=State::Paused;
                    else if(state==State::Paused) state=State::Playing;
                }
                if(kp->code==K::Enter){
                    if(state==State::Title||state==State::GameOver) startGame();
                }
                // SPACE: release chain (only when attached)
                // When free/retracting, SPACE cancels retract and re-releases
                if(kp->code==K::Space){
                    if(state==State::Playing){
                        if(mower.chainState==ChainState::Attached){
                            // Launch ball downward with mower velocity + bonus
                            mower.chainState=ChainState::Free;
                            mower.freeTimer=0.f;
                            mower.ballVel += mower.vel*0.4f + sf::Vector2f{0.f, 80.f};
                        } else if(mower.chainState==ChainState::Retracting){
                            // Re-release while retracting
                            mower.chainState=ChainState::Free;
                            mower.freeTimer=0.f;
                        }
                        // If already free, do nothing (let timer auto-retract)
                    }
                    if(state==State::Title||state==State::GameOver) startGame();
                }
            }
        }

        if(state==State::Playing)
        {
            timer-=dt;
            if(timer<=0.f){timer=0.f;state=State::GameOver;hiScore=std::max(hiScore,score);}

            // Mower movement
            sf::Vector2f dir{};
            using K=sf::Keyboard::Key;
            if(sf::Keyboard::isKeyPressed(K::W)||sf::Keyboard::isKeyPressed(K::Up))    dir.y-=1.f;
            if(sf::Keyboard::isKeyPressed(K::S)||sf::Keyboard::isKeyPressed(K::Down))  dir.y+=1.f;
            if(sf::Keyboard::isKeyPressed(K::A)||sf::Keyboard::isKeyPressed(K::Left))  dir.x-=1.f;
            if(sf::Keyboard::isKeyPressed(K::D)||sf::Keyboard::isKeyPressed(K::Right)) dir.x+=1.f;
            if(vlen(dir)>0.f) dir=vnorm(dir);
            mower.vel=dir*mower.speed();
            mower.pos+=mower.vel*dt;
            mower.pos.x=std::max(30.f,std::min(mower.pos.x,(float)WIN_W-30.f));
            mower.pos.y=std::max(18.f,std::min(mower.pos.y,GRASS_H-18.f));

            // ── Ball physics by chain state ─────────────
            float floorY=(float)WIN_H-46.f-BALL_R;

            if(mower.chainState==ChainState::Attached){
                // Normal pendulum
                mower.ballVel.y+=GRAVITY*dt;
                mower.ballPos+=mower.ballVel*dt;
                // Enforce chain length
                sf::Vector2f tb=mower.ballPos-mower.pos;
                float d=vlen(tb);
                if(d>CHAIN_LEN){
                    sf::Vector2f n2=tb/d;
                    mower.ballPos=mower.pos+n2*CHAIN_LEN;
                    float vn=mower.ballVel.x*n2.x+mower.ballVel.y*n2.y;
                    if(vn>0.f){mower.ballVel.x-=vn*n2.x*0.85f;mower.ballVel.y-=vn*n2.y*0.85f;}
                }
            }
            else if(mower.chainState==ChainState::Free){
                // Free fall
                mower.ballVel.y+=GRAVITY*dt;
                mower.ballPos+=mower.ballVel*dt;
                mower.freeTimer+=dt;
                // Auto-start retract after FREE_TIME
                if(mower.freeTimer>=FREE_TIME){
                    mower.chainState=ChainState::Retracting;
                }
            }
            else if(mower.chainState==ChainState::Retracting){
                // Pull ball toward mower with increasing force
                sf::Vector2f toMower=mower.pos-mower.ballPos;
                float dist=vlen(toMower);
                if(dist<20.f){
                    // Snapped back
                    mower.chainState=ChainState::Attached;
                    mower.ballPos=mower.pos+sf::Vector2f{0.f,50.f};
                    mower.ballVel={};
                    mower.freeTimer=0.f;
                } else {
                    // Accelerate toward mower
                    sf::Vector2f pullDir=toMower/dist;
                    mower.ballVel+=pullDir*RETRACT_FORCE*dt;
                    // Dampen lateral velocity a bit for smoother pull
                    mower.ballVel*=0.97f;
                    mower.ballPos+=mower.ballVel*dt;
                }
            }

            // Ball boundary bounces
            if(mower.ballPos.y>floorY){
                mower.ballPos.y=floorY; mower.ballVel.y*=-0.5f;
                if(mower.chainState==ChainState::Free){
                    // Bounce triggers retract sooner
                    mower.freeTimer+=0.4f;
                }
            }
            if(mower.ballPos.x<BALL_R){mower.ballPos.x=BALL_R;mower.ballVel.x*=-0.65f;}
            if(mower.ballPos.x>(float)WIN_W-BALL_R){mower.ballPos.x=(float)WIN_W-BALL_R;mower.ballVel.x*=-0.65f;}
            if(mower.ballPos.y<GRASS_H+BALL_R){mower.ballPos.y=GRASS_H+BALL_R;mower.ballVel.y*=-0.5f;}

            // Boost
            if(mower.boosted){mower.boostTimer-=dt;if(mower.boostTimer<=0.f)mower.boosted=false;}

            // Collect items (ball touches gem/coin)
            for(auto& it:items){
                if(!it.alive) continue; it.pulse+=dt*3.f;
                if(vlen(mower.ballPos-it.pos)<BALL_R+COLLECT_R){
                    it.alive=false; score+=it.points(); burst(it.pos,it.colour(),14);
                    if(it.kind==ItemKind::Boost){mower.boosted=true;mower.boostTimer=5.f;}
                    // Collecting triggers retract
                    if(mower.chainState==ChainState::Free) mower.chainState=ChainState::Retracting;
                }
            }
            bool any=false; for(auto& it:items)if(it.alive){any=true;break;} if(!any)spawnWorld();

            // Rock collisions with ball
            for(auto& r:rocks){
                if(r.stunned){r.stunTimer-=dt;if(r.stunTimer<=0.f)r.stunned=false;continue;}
                if(vlen(mower.ballPos-r.pos)<BALL_R+ROCK_R){
                    mower.ballVel=vnorm(mower.ballPos-r.pos)*260.f;
                    r.stunned=true; r.stunTimer=1.5f; burst(r.pos,{200,200,200,255},6); score+=5;
                    if(mower.chainState==ChainState::Free) mower.freeTimer+=0.3f;
                }
            }
            // Rock collision with mower
            for(auto& r:rocks){
                if(r.stunned) continue;
                if(vlen(mower.pos-r.pos)<32.f){
                    lives--; burst(mower.pos,{255,80,80,255},14);
                    r.stunned=true; r.stunTimer=2.f;
                    mower.pos+=vnorm(mower.pos-r.pos)*40.f;
                    mower.ballVel={(float)(std::rand()%200-100),-150.f};
                    if(lives<=0){state=State::GameOver;hiScore=std::max(hiScore,score);}
                }
            }

            for(auto& p:particles){p.life-=dt;p.pos+=p.vel*dt;p.vel*=0.92f;}
            particles.erase(std::remove_if(particles.begin(),particles.end(),[](const Particle& p){return p.life<=0.f;}),particles.end());
        }

        // ── Draw ──────────────────────────────────────────
        win.clear({140,95,50,255});
        win.draw(grass); win.draw(grassEdge);

        // Rocks
        for(auto& r:rocks){
            rockShape.setPosition(r.pos);
            rockShape.setFillColor(r.stunned?sf::Color{180,180,255,255}:sf::Color{110,110,110,255});
            win.draw(rockShape);
        }

        // Items
        for(auto& it:items){
            if(!it.alive) continue;
            float bob=std::sin(it.pulse)*5.f;
            sf::Vector2f dp=it.pos+sf::Vector2f{0.f,bob};
            if(it.kind==ItemKind::Gem){
                gemShape.setFillColor(it.colour()); gemShape.setPosition(dp); win.draw(gemShape);
                sf::CircleShape shine(5.f); shine.setFillColor({220,245,255,160}); shine.setOrigin({5.f,5.f});
                shine.setPosition(dp+sf::Vector2f{-5.f,-8.f}); win.draw(shine);
            } else if(it.kind==ItemKind::Coin){
                coinShape.setPosition(dp); coinShape.setFillColor(it.colour()); win.draw(coinShape);
                sf::CircleShape inner(COLLECT_R-8.f); inner.setFillColor({220,160,20,255}); inner.setOrigin({COLLECT_R-8.f,COLLECT_R-8.f});
                inner.setPosition(dp); win.draw(inner);
            } else {
                boostShape.setPosition(dp);
                boostShape.setFillColor({255,(uint8_t)(80+40*std::sin(it.pulse*2)),50,255});
                win.draw(boostShape);
            }
        }

        // Particles
        for(auto& p:particles){
            float a=p.life/p.maxLife; sf::Color c=p.col; c.a=(uint8_t)(a*255);
            partShape.setPosition(p.pos); partShape.setFillColor(c); win.draw(partShape);
        }

        // Chain + ball + mower
        if(state==State::Playing||state==State::Paused){
            // Draw chain
            bool drawChain = (mower.chainState==ChainState::Attached || mower.chainState==ChainState::Retracting);
            if(drawChain){
                int segs=14;
                sf::Vector2f step=(mower.ballPos-mower.pos)/(float)segs;
                for(int i=0;i<segs;i++){
                    sf::Vector2f a=mower.pos+(float)i*step;
                    sf::Vector2f b=mower.pos+(float)(i+1)*step;
                    // Retracting chain glows orange
                    sf::Color cc;
                    if(mower.chainState==ChainState::Retracting)
                        cc=(i%2==0)?sf::Color{200,120,30,255}:sf::Color{255,160,50,255};
                    else
                        cc=(i%2==0)?sf::Color{90,90,90,255}:sf::Color{140,140,140,255};
                    sf::Vertex seg[2]={{a,cc},{b,cc}};
                    win.draw(seg,2,sf::PrimitiveType::Lines);
                }
            }

            // Ball color by state
            sf::Color ballCol;
            if(mower.chainState==ChainState::Free)       ballCol={220,60,60,255};   // red = free
            else if(mower.chainState==ChainState::Retracting) ballCol={255,140,30,255}; // orange = coming back
            else ballCol=mower.boosted?sf::Color{255,120,20,255}:sf::Color{60,60,180,255}; // blue = normal

            ballShape.setPosition(mower.ballPos);
            ballShape.setFillColor(ballCol);
            win.draw(ballShape);
            // Ball shine
            sf::CircleShape bshine(5.f); bshine.setFillColor({200,200,255,130}); bshine.setOrigin({5.f,5.f});
            bshine.setPosition(mower.ballPos+sf::Vector2f{-5.f,-5.f}); win.draw(bshine);

            // Mower
            mowerBody.setPosition(mower.pos);
            mowerBody.setFillColor(mower.boosted?sf::Color{255,180,30,255}:sf::Color{60,60,60,255});
            win.draw(mowerBody);
            wheelL.setPosition(mower.pos+sf::Vector2f{-20.f,14.f}); win.draw(wheelL);
            wheelR.setPosition(mower.pos+sf::Vector2f{20.f,14.f});  win.draw(wheelR);
            riderBody.setPosition(mower.pos+sf::Vector2f{0.f,-28.f}); win.draw(riderBody);
            riderHead.setPosition(mower.pos+sf::Vector2f{0.f,-40.f}); win.draw(riderHead);
            sf::RectangleShape cap({22.f,7.f}); cap.setFillColor({40,40,80,255});
            cap.setPosition(mower.pos+sf::Vector2f{-11.f,-50.f}); win.draw(cap);
        }

        // HUD
        hudPanel.setPosition({0.f,(float)WIN_H-46.f}); win.draw(hudPanel);

        if(hasFont){
            auto mkT=[&](const std::string& s,unsigned sz,sf::Color col,sf::Vector2f pos){
                sf::Text t(font,s,sz); t.setFillColor(col); t.setPosition(pos); win.draw(t);
            };

            std::ostringstream ss; ss<<"SCORE: "<<score;
            mkT(ss.str(),20,sf::Color::White,{10.f,(float)WIN_H-34.f});

            std::ostringstream ts; ts<<"TIME: "<<(int)timer;
            mkT(ts.str(),20,timer<=10.f?sf::Color{255,80,80,255}:sf::Color::White,{(float)WIN_W/2.f-45.f,(float)WIN_H-34.f});

            // Lives as circles
            for(int i=0;i<3;i++){
                sf::CircleShape lc(8.f); lc.setOrigin({8.f,8.f});
                lc.setFillColor(i<lives?sf::Color{255,70,70,255}:sf::Color{80,30,30,255});
                lc.setPosition({(float)WIN_W-40.f-(float)(2-i)*24.f,(float)WIN_H-23.f});
                win.draw(lc);
            }

            // Chain state hint
            if(mower.chainState==ChainState::Free){
                // Show countdown bar
                float ratio=mower.freeTimer/FREE_TIME;
                sf::RectangleShape bar({120.f*(1.f-std::min(ratio,1.f)),8.f});
                bar.setFillColor({255,200,50,255});
                bar.setPosition({(float)WIN_W/2.f+60.f,(float)WIN_H-28.f});
                win.draw(bar);
                mkT("FREE",14,{255,80,80,255},{(float)WIN_W/2.f+60.f,(float)WIN_H-44.f});
            } else if(mower.chainState==ChainState::Retracting){
                mkT("PULLING BACK...",14,{255,160,40,255},{(float)WIN_W/2.f+60.f,(float)WIN_H-34.f});
            } else if(mower.boosted){
                mkT("BOOST!",18,{255,200,0,255},{(float)WIN_W/2.f+60.f,(float)WIN_H-34.f});
            } else {
                mkT("SPACE=Release",13,{160,160,160,255},{(float)WIN_W/2.f+60.f,(float)WIN_H-34.f});
            }

            // Overlays
            auto overlay=[&](const std::string& t1,const std::string& t2){
                sf::RectangleShape bg({560.f,220.f}); bg.setFillColor({0,0,0,185});
                bg.setPosition({(float)WIN_W/2.f-280.f,(float)WIN_H/2.f-110.f}); win.draw(bg);
                sf::Text tx1(font,t1,30); tx1.setFillColor(sf::Color::Yellow);
                auto r1=tx1.getLocalBounds(); tx1.setOrigin({r1.size.x/2.f,r1.size.y/2.f});
                tx1.setPosition({(float)WIN_W/2.f,(float)WIN_H/2.f-50.f}); win.draw(tx1);
                sf::Text tx2(font,t2,15); tx2.setFillColor(sf::Color::White);
                auto r2=tx2.getLocalBounds(); tx2.setOrigin({r2.size.x/2.f,r2.size.y/2.f});
                tx2.setPosition({(float)WIN_W/2.f,(float)WIN_H/2.f+10.f}); win.draw(tx2);
            };

            if(state==State::Title)
                overlay("MOWER CHAIN COLLECTOR","WASD=Move   SPACE=Release ball (auto-retracts)   ESC=Pause");
            if(state==State::Paused)
                overlay("PAUSED","Press ESC to resume");
            if(state==State::GameOver){
                std::ostringstream gs; gs<<"SCORE: "<<score<<"   BEST: "<<hiScore;
                overlay("GAME OVER",gs.str());
                sf::Text hint(font,"Press SPACE to play again",15);
                hint.setFillColor({200,200,200,255});
                auto r=hint.getLocalBounds(); hint.setOrigin({r.size.x/2.f,0.f});
                hint.setPosition({(float)WIN_W/2.f,(float)WIN_H/2.f+60.f}); win.draw(hint);
            }
        }

        win.display();
    }
    return 0;
}
