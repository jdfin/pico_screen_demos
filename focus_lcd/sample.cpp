
#include <cstdint>
#include <cstdio>
//
#include "hardware/gpio.h"
//
#include "pico/stdlib.h"
#include "pico/stdio.h"
#include "pico/stdio_usb.h"
#include "pico/time.h"

static constexpr int rd_gpio = 1;
static constexpr int wr_gpio = 2;
static constexpr int dc_gpio = 3;
static constexpr int cs_gpio = 4;
static constexpr int reset_gpio = 5;

static constexpr int d0_gpio = 6;
// d[n] is gpio d0_gpio + n
static constexpr uint32_t d_gpio_mask = 0xffUL << d0_gpio;


// configure one line as output with initial value
static void init_gpio(int gpio_num, int val)
{
   gpio_init(gpio_num);
   gpio_put(gpio_num, val);
   gpio_set_dir(gpio_num, GPIO_OUT);
}


// configure all gpios as needed
static void init()
{
   init_gpio(rd_gpio, 1);
   init_gpio(wr_gpio, 1);
   init_gpio(dc_gpio, 1);
   init_gpio(cs_gpio, 1);
   init_gpio(reset_gpio, 1);
   gpio_init_mask(d_gpio_mask);
   gpio_put_masked(d_gpio_mask, 0);
   gpio_set_dir_masked(d_gpio_mask, d_gpio_mask);
}
  

// reset module
static void reset()
{
   gpio_put(reset_gpio, 1);
   sleep_ms(10);
   gpio_put(reset_gpio, 0);
   sleep_ms(10);
   gpio_put(reset_gpio, 1);
   sleep_ms(120);
}


// write byte, command or data
static void write(uint8_t b, int dc)
{
   gpio_put(rd_gpio, 1);
   gpio_put(wr_gpio, 1);
   gpio_put(dc_gpio, dc);
   gpio_put(cs_gpio, 0);
   gpio_put_masked(d_gpio_mask, (uint32_t(b) << d0_gpio));
   gpio_put(wr_gpio, 0);
   gpio_put(wr_gpio, 1);
   gpio_put(cs_gpio, 1); 
}


// write command byte
static void write_command(uint8_t cmd)
{
   write(cmd, 0);
}


// write command byte
static void write_data(uint8_t dat)
{
   write(dat, 1);
}


static void init_module(void)
{
  write_command(0xC8);       //Set EXTC
  write_data(0xFF);
  write_data(0x93);
  write_data(0x42);
 
  write_command(0x36); //Memory Access Control
  write_data(0x08); //MY,MX,MV,ML,BGR,MH

  write_command(0x3A); //Pixel Format Set
  write_data(0x55); //DPI [2:0],DBI [2:0]

  write_command(0xC0); //Power Control 1
  write_data(0x0C); //VRH[5:0]
  write_data(0x06); //VC[3:0]

  write_command(0xC1);  //Power Control 2
  write_data(0x20); //SAP[2:0],BT[3:0]

  write_command(0xC5); //VCOM
  write_data(0XE7); //C8++

  write_command(0xB1);      
  write_data(0x00);     
  write_data(0x1B);

  write_command(0xB4);      
  write_data(0x02);
  
  write_command(0xb6);  
  write_data(0x0a);
  write_data(0xE0);//SS GS

//*****************GAMMA*****************  
  write_command(0xE0);
  write_data(0x00);//P01-VP63   
  write_data(0x04);//P02-VP62   
  write_data(0x09);//P03-VP61   
  write_data(0x05);//P04-VP59   
  write_data(0x13);//P05-VP57   
  write_data(0x09);//P06-VP50   
  write_data(0x35);//P07-VP43   
  write_data(0x69);//P08-VP27,36
  write_data(0x46);//P09-VP20   
  write_data(0x04);//P10-VP13   
  write_data(0x0C);//P11-VP6    
  write_data(0x09);//P12-VP4    
  write_data(0x15);//P13-VP2    
  write_data(0x16);//P14-VP1    
  write_data(0x0F);//P15-VP0    
  
  write_command(0xE1);
  write_data(0x00);//P01
  write_data(0x1F);//P02
  write_data(0x20);//P03
  write_data(0x03);//P04
  write_data(0x0F);//P05
  write_data(0x05);//P06
  write_data(0x38);//P07
  write_data(0x55);//P08
  write_data(0x4C);//P09
  write_data(0x04);//P10
  write_data(0x0E);//P11
  write_data(0x0B);//P12
  write_data(0x37);//P13
  write_data(0x37);//P14
  write_data(0x0F);//P15
//********Window****************
  write_command(0x2A); //320
  write_data(0x00);
  write_data(0x00);
  write_data(0x01);
  write_data(0x3F);

  write_command(0x2B); //240
  write_data(0x00);
  write_data(0x00);
  write_data(0x00);
  write_data(0xEF);
  //****************************** 
  write_command(0x11);//Exit Sleep
  sleep_ms(120);
  write_command(0x29);//Display On
  write_command(0x2c);    
}


int main()
{
  stdio_init_all();

  while (!stdio_usb_connected())
    tight_loop_contents();

  printf("\n");
  printf("hello\n");
  printf("\n");

  init();
  reset();
  init_module();
}
