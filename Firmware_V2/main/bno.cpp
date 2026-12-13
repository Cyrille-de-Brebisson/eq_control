#ifdef BNO // BNO does not work...
      // I have tried and tried and never could do the reverse computation...
      // simillary I could not get the homing to work...
#include "system.h"
static double const PI= 3.14159265358979323846264338327;

// Simple 3D vector with rotations
struct Vec { double x=0.0f, y=0.0f, z=0.0f;
Vec(double x=0.0f, double y=0.0f, double z=0.0f): x(x), y(y), z(z) {}
double sqlength() const { return x*x+y*y+z*z; } // square of length
double length() const { return sqrt(x*x+y*y+z*z); }
Vec &normalize() { double l= length(); if (l<1e-6) return *this; x/= l, y/= l, z/= l; return *this; } // Actually normalizes this! and returns it if needed
Vec operator-(Vec const &v) const { return Vec(x-v.x, y-v.y, z-v.z); }
Vec operator-() const { return Vec(-x, -y, -z); }
Vec operator+(Vec const &v) const { return Vec(x+v.x, y+v.y, z+v.z); }
Vec operator*(double s) const { return Vec(x*s, y*s, z*s); }
Vec operator*(Vec const &b) const { return Vec(y*b.z-z*b.y, z*b.x-x*b.z, x*b.y-y*b.x); };
static double dot(Vec const &a, Vec const &b) { return a.x*b.x + a.y*b.y + a.z*b.z; };
//Vec rotx(double a) const { return Vec(x, y*cos(a)-z*sin(a), y*sin(a)+z*cos(a)); }; do not use without verifying sign conventions!
//Vec roty(double a) const { return Vec(x*cos(a)+z*sin(a), y, -x*sin(a)+z*cos(a)); }; do not use without verifying sign conventions!
Vec rotz(double a) const { return Vec(x*cos(a)+y*sin(a), x*sin(a)-y*cos(a), z); }; // This one also seems to have a sign issue, but the whole system is build on this error as this is only used for the latitude adgusment. so do not change
Vec rot(double a, Vec vrot) const  // return this rotated by a rad around vector vrot
{
    vrot.normalize();
    // v= v*cos(a) + (vrot*v)*sin(a) + vrot*(vrot.v)*(1-cos(a)) 
    return *this*cos(a) + (vrot* *this)*sin(a) + vrot*dot(vrot, *this)*(1-cos(a));
};
};

// Helper: Apply all rotations to a gravity vector and return predicted sensor reading
static Vec predictSensorReading(double m1, double m2, double lat, double cx, double cy, double cz)
{
    // We build a basis (3 vectors) and apply the various rotation in turn
    // We build a basis and not a single vector to record the axial rotation of the system..
    // Here, Y is vertical, X is to the "right" and Z is depth....

    // first rotation is latitude
    Vec A1 = Vec(1,0,0).rotz(lat).normalize();
    Vec A2 = Vec(0,1,0).rotz(lat).normalize();
    Vec A3 = Vec(0,0,1).rotz(lat).normalize();

    // 2nd rotation is ortogonal to A1 axis and by angle m1, hence the - and A1/A2 swap
    Vec B1= (-A2).rot(m1, A1).normalize(); // A1 is now my new gravity vector
    Vec B2= A1.rot(m1, A1).normalize();
    Vec B3= A3.rot(m1, A1).normalize();

    // And we finish with the dec rotation. Same as above...
    Vec C1= (-B2).rot(m2, B1).normalize();
    Vec C2= B1.rot(m2, B1).normalize();
    Vec C3= B3.rot(m2, B1).normalize();

    // // Now apply the mounting errors...
    // Rotate C2 and C3 around local X axis (C1) by cx
    C2 = C2.rot(cx, C1); C3 = C3.rot(cx, C1);
    // Rotate C1 and C3 around local Y axis (C2) by cy
    C1 = C1.rot(cy, C2); C3 = C3.rot(cy, C2).normalize();
    // // Rotate C1 and C2 around local Z axis (C3) by cz
    C1 = C1.rot(cz, C3).normalize(); C2 = C2.rot(cz, C3).normalize();

    return Vec(-C1.y, C2.y, -C3.y);
}

struct Measurement { double m1, m2; Vec measured; };
struct Calibration { double rot; double cx, cy, cz; }; // calibration rotation angles (misalignment)

// given sample measurements and the initial rotation
// to generate calibration data to be used later
// The assumption is that this would be called once to find the error in sensor position for later use...
// The least square method seems to work properly, giving results 100% in line with a 3D scan of the whole space and a similar per measurement error...
// and least squre is significantly faster...
static Calibration calibrate(Measurement const *m, int nb_measurements, double rot)
{
    //printf("start calib %d\r\n", nb_measurements);
    Calibration res= { rot, 0.0f, 0.0f, 0.0f };
    // Simple least-squares fitting using gradient descent
    double rate = 0.5f;
    for (int iter = 0; iter < 15; iter++)
    {
        double qx = 0.0f, qy = 0.0f, qz = 0.0f, se= 0;
        for (int i = 0; i < nb_measurements; i++)
        {
            Vec pred = predictSensorReading(m[i].m1, m[i].m2, rot, res.cx, res.cy, res.cz);
            double e_sq = (pred-m[i].measured).sqlength();
            se+= e_sq;
            // Finite difference gradients
            double e1_sq = (predictSensorReading(m[i].m1, m[i].m2, rot, res.cx + 0.001f, res.cy, res.cz)-m[i].measured).sqlength();
            double e2_sq = (predictSensorReading(m[i].m1, m[i].m2, rot, res.cx, res.cy + 0.001f, res.cz)-m[i].measured).sqlength();
            double e3_sq = (predictSensorReading(m[i].m1, m[i].m2, rot, res.cx, res.cy, res.cz + 0.001f)-m[i].measured).sqlength();
            qx += (e1_sq - e_sq) / 0.001f;
            qy += (e2_sq - e_sq) / 0.001f;
            qz += (e3_sq - e_sq) / 0.001f;
        }
        vTaskDelay(1);
        //printf("general error :%.5f\r\n", sqrt(se)/nb_measurements);
        res.cx -= rate * qx / nb_measurements;
        res.cy -= rate * qy / nb_measurements;
        res.cz -= rate * qz / nb_measurements;
        rate *= 0.95f;
    }
    //printf("calib done %f %f %f\r\n", res.cx, res.cy, res.cz);
    return res;
}
// static Calibration calibrate_2(Measurement const *m, int nb_measurements, double rot)
// {
//     Calibration res= { rot, 0.0f, 0.0f, 0.0f }; double er= DBL_MAX;
//     // Simple least-squares fitting using gradient descent
//     for (double cx= -5*PI_F/180; cx<5*PI_F/180; cx+= 10*PI_F/180/50)
//     {
//         for (double cy= -5*PI_F/180; cy<5*PI_F/180; cy+= 10*PI_F/180/50)
//             for (double cz= -5*PI_F/180; cz<5*PI_F/180; cz+= 10*PI_F/180/50)
//             {
//                 double se= 0;
//                 for (int i = 0; i < nb_measurements; i++)
//                 {
//                     Vec pred = predictSensorReading(m[i].inputs.m1, m[i].inputs.m2, rot, cx, cy, cz);
//                     se+= (pred-m[i].measured).sqlength();
//                 }
//                 if (se<er) { er= se; res.cx= cx; res.cy= cy; res.cz= cz; }
//             }
//         trace("general error :%.5f\r\n", sqrt(er)/nb_measurements);
//     }
//     return res;
// }

//struct Vec3 { float x=0.0f, y=0.0f, z=0.0f; };

namespace BNO055 {
    void writeReg(uint8_t reg, uint8_t v)
    {
        uint8_t t[2]= { reg, v };
        I2C.send(1, t, 2);
        //trace("BNO write %x = %02x\r\n", reg, v);
    }
    bool read(uint8_t reg, int len, uint8_t *buffer)
    {
        esp_err_t er= I2C.read(1, 1, &reg, len, buffer);
        if (er==0) return true;
        //trace("BNO read error %d\r\n", er);
        return false;
    }
    void getCalib(uint8_t d[22]) { read(0x55, 22, d); } // get the calibration data from the sensor to save it to flash and reuse later at startup...
    void setCalib(uint8_t const d[22])  // reset calib data to the sensor
    { 
        uint8_t t[23]; t[0]= 0x55; memcpy(t+1, d, 22);
        I2C.send(1, t, 23);
    }

    #ifdef _MSC_VER
        esp_err_t I2CRead(int device, int len1, uint8_t *out, int len2, uint8_t *in)
        {
            if (device==1 && len1==1 && out[0]==0) { in[0]= 0xa0; return 0; } // module type
            if (device==1 && len1==1 && out[0]==0x34) { in[0]= 0x10; return 0; } // temperature
            if (device==1 && len1==1 && out[0]==0x2e && len2==6) 
            { 
                Vec v= predictSensorReading(scope.motor1angle*PI/180.0, scope.motor2angle*PI/180.0, scope.latitude*PI/180.0, 0.02, 0.04, 0.05);
                int16_t*d=(int16_t*)in;
                d[0]= int16_t(v.x*981); d[1]= int16_t(v.y*981); d[2]= int16_t(v.z*981);
                return 0; 
            }
            return 1;
        }

    #endif

    bool begin(uint8_t const *calibData= nullptr)
    {
        I2C.setupDevice(1, 0x29, 400000);
        #ifdef _MSC_VER
            I2C._read= I2CRead;
        #endif
        vTaskDelay(700/portTICK_PERIOD_MS); // wait for reboot
        uint8_t b; read(0, 1, &b); //  register 0 is chip id, which should be a0
        //trace("Start BNO recev %0x\r\n", b);
        if (b!=0xa0) return false; // check chip id
        //trace("BNO begin calib:%s\r\n", calibData!=nullptr?"yes":"no");
        //writeReg(0x3f, 0x20); vTaskDelay(700/portTICK_PERIOD_MS); // reboot
        writeReg(0x7, 0);       // set page 0
        writeReg(0x3d, 0); vTaskDelay(50/portTICK_PERIOD_MS); // set in config mode 
        writeReg(0x40, 1); // reg 40 is temp source Set to gyro which is supposed to be better
        writeReg(0x41, 0x21); // axis mapping. inverts x and y here... should be parametrized? 2 bit per axis
        writeReg(0x42, 0);    // axis direction inversion (1 bit per axis)
        writeReg(0x3e, 0); vTaskDelay(50/portTICK_PERIOD_MS); // normal power mode
        read(0x3f, 1, &b);         // read sys trigger (should be 0)
        writeReg(0x3f, b|0x80); vTaskDelay(50/portTICK_PERIOD_MS);  // use external cristal
        //if (calibData!=nullptr) setCalib(calibData);
        writeReg(0x3d, 0x08); vTaskDelay(50 / portTICK_PERIOD_MS); // c is full fusion. // 8 is only gyro/accelerometer
        return true;
    }
    uint8_t getTemp() { uint8_t b; read(0x34, 1, &b); return b; } // temperature...
    struct bno055_calibration_t { uint8_t sys, gyro, accel, mag; };
    bno055_calibration_t getCalibrationStatus()
    {
        uint8_t calData; read(0x35, 1, &calData);
        return {uint8_t((calData >> 6) & 0x03), uint8_t((calData >> 4) & 0x03), uint8_t((calData >> 2) & 0x03), uint8_t(calData & 0x03) };
    }
    /*bool getQuaternion(Quaternion &q) 
    {
        uint8_t buffer[8]; if (!read(0x20, 8, buffer)) return false; // quaternions as s.1.14 bit precision integers
        float const scale = 1 << 14;
        q= Quaternion(  (int16_t)((buffer[1] << 8) | buffer[0]) / scale,
                        (int16_t)((buffer[3] << 8) | buffer[2]) / scale,
                        (int16_t)((buffer[5] << 8) | buffer[4]) / scale,
                        (int16_t)((buffer[7] << 8) | buffer[6]) / scale);
        return true;
    }*/
    bool getGravity(Vec *v) 
    {
        uint8_t buffer[6]; if (!read(0x2e, 6, buffer)) { begin(); if (!read(0x2e, 6, buffer)) return false; }
        double const scale = 100.0;
        v->x= (int16_t)((buffer[1]<<8) | buffer[0]) / scale;
        v->y= (int16_t)((buffer[3]<<8) | buffer[2]) / scale;
        v->z= (int16_t)((buffer[5]<<8) | buffer[4]) / scale;
        return true;
    }
};

// Utilisation:
// 1: homeing/parking position. Startup.
//    at startup, have an idea of the physical position of the scope (including side of pier) allowing for setup of ra/dec
// 2: parking at alt/az...
struct {
    uint32_t length= sizeof(*this)-4;
    Vec angle;
    uint8_t temp= 0;
    uint8_t hasBNO:1=0, calibrated:1=0, scopeEast:1=0, zero:5=0;
    uint8_t calibrateHere:1=0, zero2:7=0;
    uint8_t zero3= 0;
} BNOData;

static struct {
    Vec BNOs; // source BNO reading....
    double m1s, m1t, m2s, m2t; // motors 1 and 2 sources and targets
    bool find= false;    // find start request
    bool finding= false; // in progress
} homing;


// These 2 functions are for interraction with the serial communications in the .ino file
uint32_t *getBNOData() // return the BNO data structure...
{
    if (!BNOData.hasBNO) return nullptr;
    return &BNOData.length;
}


static uint32_t targetBNOCalib= 0, nbMeasurement= 0; // targetBNOCalib is for calibration...
static struct { 
    uint32_t pack, size; // for sending... with 4 byte packing!
    Measurement BNOCalib[200];
} calData;

uint32_t *execBNO(char cmd, uint32_t i, uint32_t j) // perform a BNO actions from serial command.
{
    if (cmd=='0')
    {   // start callibration with parameter 'i' which is the nb of grid lines in each direction...
        // This will cause the telescope to go through i*i positions, record BNO readings and then
        // calculate BNO mounting error (cx, cy, cz) for later back calculations...
        if (i>15) i=15;
        nbMeasurement= 0;
        double m2s= 360/(i-1);
        // For loop for first motor (ra)
        for (double m1=scope.minRaAngle; m1<=scope.maxRaAngle+0.1; m1+= (scope.maxRaAngle-scope.minRaAngle)/(i-1))
        {
            // for motor 2, we do a right/left sweep on pass in one direction, one in the other, to speed up things...
            // m2s indicates the direction..
            double m2= m2s>0? -180 : 180;
            while (true)
            {
                if (m2s<0) { if (m2<-180.1) break; } else if (m2>180.1) break; // end of loop...
                // Check if position is above horizon?
                Vec p= predictSensorReading(m1*PI/180, m2*PI/180, scope.latitude*PI/180, 0, 0, 0);
                // 	alt = asin(sin(dec)*sin(lat) + cos(dec)*cos(lat)*cos(ra));
                // trace("%.0f, %.0f, ->%.0f\r\n", m1, m2, asin(p.x)*180/PI);
                if (p.x>0)
                {
                    calData.BNOCalib[nbMeasurement].m1= m1; calData.BNOCalib[nbMeasurement].m2= m2;
                    // trace("{%.0f, %.0f},\r\n", ra, dec);
                    nbMeasurement++;
                    if (nbMeasurement==sizeof(calData.BNOCalib)/sizeof(calData.BNOCalib[0])) goto done; // full list :-( stop there...
                }
                m2+= m2s; // next
            }
            m2s= -m2s;    // swap direction...
        }
        done:
        // trace("//%d items\r\n", nbMeasurement);

        // request start of calibration process which happens in BNO task!
        targetBNOCalib= 0;
        BNOData.calibrateHere= true;
        return nullptr;
    }
    if (cmd=='1') // print calib data
    {
        //printf("M:%d m.mes:%d\r\n", sizeof(calData.BNOCalib[0]), ((uint8_t*)&calData.BNOCalib[0].measured.x)-((uint8_t*)&calData.BNOCalib[0]));
        calData.size= nbMeasurement*sizeof(calData.BNOCalib[0]);
        return &calData.size;
    }

    if (cmd=='2') // Find "home" by maximizing bno.x and bno.y
    {
        homing.finding= false; homing.find= true; 
    }
    if (cmd=='3') // Find "home" by maximizing bno.x and bno.y
    {
        homing.find= false; homing.finding= false;
    }
    //if (cmd=='2') MyTelescope->set_utcdate(j);
    return nullptr;
}

// Main BNO task.
// read BNO quaternion every 2s and calculate the scope ra/dec from it if calibrated...
// else, wait until told to calibrate here (save calibration data for next run)
void BNOTask(void *)
{
    struct { uint8_t calib[22]; bool valid= false; Calibration cal; } HWBNOCalib; // structure that will be saved in flash

    int TODO; // add BNO calib store...
    //if (alpaca->load("BNO", (uint8_t*)&BNOCalib, sizeof(BNOCalib))) 
    //{
    //    if (!BNO055::begin(BNOCalib.calib)) vTaskDelete(nullptr);
    //    BNOData.hasOffset1= true;
    //} else
        if (!BNO055::begin()) vTaskDelete(nullptr);

    while (true)
    {
        vTaskDelay(1000/portTICK_PERIOD_MS); // every 1s

        // Get the data from sensor
        if (!BNO055::getGravity(&BNOData.angle)) { BNOData.hasBNO= false; continue; }
        BNOData.temp= BNO055::getTemp();
        BNOData.hasBNO= true;
        // if (!BNOData.calibrateHere) printf("BNO read %f %f %f\r\n", BNOData.angle.x, BNOData.angle.y, BNOData.angle.z);

        // get LST from GPS or ascom time + site_latitude
        //float lst= BNOData.lst= scope.lst; // this is in 24h format!
        //trace("lst:%f %d\n", lst, int(MyTelescope->UTCTimeDelta));

        if (homing.find)
        {
            if (!homing.finding)
            { // first pass!
                homing.m1s= scope.motor1angle; homing.m2s= scope.motor2angle; homing.BNOs= BNOData.angle;
                homing.m1t= homing.m1s; homing.m2t= homing.m2s+2;
                homing.finding= true;
                scope.park(homing.m1t, homing.m2t);
            }
            if (fabs(scope.motor1angle-homing.m1t)>0.1 || fabs(scope.motor2angle-homing.m2t)>0.1) // Are we where we need to be?
            {
                // no...
                if (scope.parking) continue; // are we moving toward it? yes, do nothing..
            }
            // We are at target destination... See if how things improved! We want to maxmimize x and y and set z to 0 if possible
            Vec d= BNOData.angle-homing.BNOs;
            trace("  %.1f->%.1f  %.1f->%.1f  %.4f %.4f %.4f\r\n", homing.m1s, homing.m1t, homing.m2s, homing.m2t, d.x, d.y, d.z);
            if (d.x>0.02) { homing.m2t+= homing.m2t-homing.m2s; } // same direction...
            else if (d.x<-0.02) { homing.m2t-= homing.m2t-homing.m2s; } // reverse direction...
            else if (d.y>0.02) { homing.m1t+= homing.m1t-homing.m2s; } // same direction...
            else if (d.y<-0.02) { homing.m1t-= homing.m1t-homing.m2s; } // reverse direction...
            homing.m1s= scope.motor1angle; homing.m2s= scope.motor2angle; homing.BNOs= BNOData.angle;
            scope.park(homing.m1t, homing.m2t);
            continue; // continue looking!
        }

        if (BNOData.calibrateHere) // calibrate if requested and has lst
        {
            if (fabs(scope.motor1angle-calData.BNOCalib[targetBNOCalib].m1)>0.1 || fabs(scope.motor2angle-calData.BNOCalib[targetBNOCalib].m2)>0.1) // Are we where we need to be?
            {
                // no...
                if (scope.parking) continue; // are we moving toward it? yes, do nothing..
                // trace("  {%.1f, %.1f,", BNOCalib[targetBNOCalib].m1, BNOCalib[targetBNOCalib].m2);
                scope.park(calData.BNOCalib[targetBNOCalib].m1, calData.BNOCalib[targetBNOCalib].m2); // tell scope to go to position..
                continue;
            }
            // At destination...
            calData.BNOCalib[targetBNOCalib].measured= Vec(BNOData.angle.x, BNOData.angle.y, BNOData.angle.z); // record measurement...
            // trace(" {%.6f, %.6f, %.6f}}, // %d\r\n", BNOCalib[targetBNOCalib].measured.x, BNOCalib[targetBNOCalib].measured.y, BNOCalib[targetBNOCalib].measured.z, targetBNOCalib+1);
            // printf("  {%.1f, %.1f, {%.6f, %.6f, %.6f}}, // %d\r\n", BNOCalib[targetBNOCalib].m1, BNOCalib[targetBNOCalib].m2, BNOCalib[targetBNOCalib].measured.x, BNOCalib[targetBNOCalib].measured.y, BNOCalib[targetBNOCalib].measured.z, targetBNOCalib+1);
            if (++targetBNOCalib<nbMeasurement) continue; // go on to the next measurement! if needed..
            // normalize all measurements..
            for (int i=0; i<nbMeasurement; i++) calData.BNOCalib[i].m1*= PI/180, calData.BNOCalib[i].m2*= PI/180, calData.BNOCalib[i].measured.normalize();
            scope.park(); // go to park when done!
            HWBNOCalib.cal= calibrate(calData.BNOCalib, nbMeasurement, scope.latitude*PI/180); // calibrate
            calData.BNOCalib[nbMeasurement].m1= 12345; calData.BNOCalib[nbMeasurement].m2= 0;
            calData.BNOCalib[nbMeasurement].measured= Vec(HWBNOCalib.cal.cx, HWBNOCalib.cal.cy, HWBNOCalib.cal.cz);
            nbMeasurement++;
            BNOData.calibrateHere= false;
            HWBNOCalib.valid= true; BNOData.calibrated= true;
        }
        if (!HWBNOCalib.valid) { continue; } // not calibrated, nothing we can do!

        // Apply the saved offset before the live BNO rotation so the sensor forward vector is corrected into the
        // telescope frame, then convert the resulting world-space forward vector to az/alt.
        // BNOData.hasValue= true;
    }
}
#endif